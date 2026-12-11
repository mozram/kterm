#include <QAction>
#include <QApplication>
#include <QCommandLineParser>
#include <QCryptographicHash>
#include <QColor>
#include <QCursor>
#include <QDBusConnection>
#include <QDBusError>
#include <QDir>
#include <QEvent>
#include <QGuiApplication>
#include <QHideEvent>
#include <QIcon>
#include <QFile>
#include <QMainWindow>
#include <QMenu>
#include <QProcess>
#include <QPalette>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QStyle>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QTextStream>
#include <QLocalServer>
#include <QLocalSocket>
#include <QDebug>
#include <QWindow>
#include <KWindowEffects>
#include <qtermwidget.h>
#include <functional>
#include <vector>
#include <cstdio>

namespace {

constexpr auto kServerName = "kterm-instance";
constexpr auto kAppName = "kterm";

enum class Command {
    Toggle,
    Show,
    Hide,
    Quit
};

struct Options {
    Command command = Command::Toggle;
    int widthPercent = 85;
    int heightPercent = 45;
    bool widthSpecified = false;
    bool heightSpecified = false;
    QStringList shellArgs;
};

QString configPath()
{
    const QString path = QDir::homePath() + QStringLiteral("/.config/kterm/config.ini");
    const QString legacyPath = QDir::homePath()
                               + QStringLiteral("/.config/alacridrop/config.ini");
    if (!QFile::exists(path) && QFile::exists(legacyPath)) {
        QSettings legacy(legacyPath, QSettings::IniFormat);
        QSettings migrated(path, QSettings::IniFormat);
        for (const QString &key : legacy.allKeys())
            migrated.setValue(key, legacy.value(key));
        migrated.sync();
        if (migrated.status() != QSettings::NoError)
            qWarning() << "Could not migrate the old AlacriDrop configuration.";
    }
    return path;
}

bool validPercent(const QString &value, int *result)
{
    bool ok = false;
    const int percent = value.toInt(&ok);
    if (!ok || percent < 10 || percent > 100)
        return false;
    *result = percent;
    return true;
}

enum class IpcResult {
    NotRunning,
    Sent,
    Failed
};

IpcResult sendCommand(const QString &command)
{
    QLocalSocket socket;
    socket.connectToServer(QLatin1String(kServerName));
    if (!socket.waitForConnected(500))
        return IpcResult::NotRunning;

    socket.write(command.toUtf8() + '\n');
    if (!socket.waitForBytesWritten(500)) {
        qCritical() << "Could not send command to the running instance:" << socket.errorString();
        return IpcResult::Failed;
    }
    socket.disconnectFromServer();
    return IpcResult::Sent;
}

class DropdownWindow final : public QMainWindow {
public:
    explicit DropdownWindow(QWidget *parent = nullptr)
        : QMainWindow(parent)
    {
        setWindowTitle(QStringLiteral("KTerm"));
        setObjectName(QLatin1String(kAppName));
        resize(900, 500);

        replaceTerminalWidget();
    }

    QTermWidget *terminalWidget() const { return m_terminalWidget; }

    QTermWidget *replaceTerminalWidget()
    {
        m_terminalWidget = new QTermWidget(0, this);
        m_terminalWidget->setAutoClose(false);
        m_terminalWidget->setHistorySize(10000);
        m_terminalWidget->setScrollBarPosition(QTermWidgetInterface::ScrollBarRight);
        setCentralWidget(m_terminalWidget);
        return m_terminalWidget;
    }

    std::function<void()> onDeactivate;
    std::function<void()> onHidden;
    std::function<void()> onPaletteChanged;

protected:
    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::WindowDeactivate && onDeactivate)
            QTimer::singleShot(0, this, onDeactivate);
        return QMainWindow::event(event);
    }

    void hideEvent(QHideEvent *event) override
    {
        QMainWindow::hideEvent(event);
        if (onHidden)
            onHidden();
    }

    void changeEvent(QEvent *event) override
    {
        QMainWindow::changeEvent(event);
        if (event->type() == QEvent::ApplicationPaletteChange && onPaletteChanged)
            onPaletteChanged();
    }

private:
    QTermWidget *m_terminalWidget = nullptr;
};

class Application final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kterm.Dropdown")

public:
    Application(const Options &options, bool startVisible)
        : m_options(options)
        , m_settings(configPath(), QSettings::IniFormat)
        , m_autoHide(m_settings.value(QStringLiteral("auto_hide"), true).toBool())
        , m_server(this)
        , m_window()
    {
        m_settings.setFallbacksEnabled(false);
        const auto configuredPercent = [this](const QString &key, int fallback) {
            int percent = 0;
            if (!validPercent(m_settings.value(key, fallback).toString(), &percent)) {
                qWarning() << "Invalid configuration value for" << key << "- using" << fallback;
                return fallback;
            }
            return percent;
        };
        if (!options.widthSpecified)
            m_options.widthPercent = configuredPercent(QStringLiteral("width_percent"), 85);
        if (!options.heightSpecified)
            m_options.heightPercent = configuredPercent(QStringLiteral("height_percent"), 45);

        bool opacityOk = false;
        const qreal configuredOpacity = m_settings.value(QStringLiteral("background_opacity"), 1.0)
                                            .toDouble(&opacityOk);
        if (!opacityOk || configuredOpacity < 0.1 || configuredOpacity > 1.0) {
            qWarning() << "background_opacity must be between 0.1 and 1.0; using 1.0.";
            m_backgroundOpacity = 1.0;
        } else {
            m_backgroundOpacity = configuredOpacity;
        }
        m_blurEnabled = m_settings.value(QStringLiteral("blur"), false).toBool();
        if (m_blurEnabled && m_backgroundOpacity >= 1.0)
            qWarning() << "blur=true requires background_opacity below 1.0.";
        m_window.setAttribute(Qt::WA_TranslucentBackground, m_backgroundOpacity < 1.0);

        m_window.onPaletteChanged = [this] {
            applyTerminalColorScheme(m_window.terminalWidget());
        };
        configureTerminalWidget();

        auto *menu = new QMenu(&m_window);
        m_toggleAction = menu->addAction(QStringLiteral("Show Terminal"));
        connect(m_toggleAction, &QAction::triggered, this, [this] { toggle(); });
        menu->addSeparator();
        m_autoHideAction = menu->addAction(QStringLiteral("Auto-hide on focus loss"));
        m_autoHideAction->setCheckable(true);
        m_autoHideAction->setChecked(m_autoHide);
        connect(m_autoHideAction, &QAction::toggled, this, [this](bool enabled) {
            m_autoHide = enabled;
            m_settings.setValue(QStringLiteral("auto_hide"), enabled);
        });
        menu->addSeparator();
        auto *quitAction = menu->addAction(QStringLiteral("Quit"));
        connect(quitAction, &QAction::triggered, qApp, &QCoreApplication::quit);

        m_tray.setIcon(QIcon::fromTheme(QStringLiteral("utilities-terminal")));
        m_tray.setToolTip(QStringLiteral("KTerm"));
        m_tray.setContextMenu(menu);
        connect(&m_tray, &QSystemTrayIcon::activated, this,
                [this](QSystemTrayIcon::ActivationReason reason) {
                    if (reason == QSystemTrayIcon::Trigger)
                        toggle();
                });
        m_tray.show();

        m_window.onDeactivate = [this] {
            if (m_autoHide && m_window.isVisible())
                hideDropdown();
        };
        m_window.onHidden = [this] { updateTrayAction(); };
        connect(&m_server, &QLocalServer::newConnection, this, [this] { acceptConnections(); });
        m_window.terminalWidget()->startShellProgram();

        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.registerObject(QStringLiteral("/org/kterm/Dropdown"), this,
                                QDBusConnection::ExportScriptableSlots)
            || !bus.registerService(QStringLiteral("org.kterm.Dropdown"))) {
            qWarning() << "Could not register KTerm's KWin interface:" << bus.lastError().message();
        }

        if (startVisible)
            showDropdown();
        else
            updateTrayAction();
    }

    bool listen()
    {
        if (m_server.listen(QLatin1String(kServerName)))
            return true;

        qCritical() << "Unable to create the instance socket:" << m_server.errorString();
        return false;
    }

    void showDropdown()
    {
        const QScreen *screen = QGuiApplication::screenAt(QCursor::pos());
        if (screen == nullptr)
            screen = QGuiApplication::primaryScreen();
        if (screen != nullptr) {
            resizeForArea(screen->availableGeometry().size());
            if (QGuiApplication::platformName() == QStringLiteral("xcb")) {
                const QRect available = screen->availableGeometry();
                m_window.move(available.x() + (available.width() - m_window.width()) / 2,
                              available.y());
            }
        }
        m_window.show();
        applyBlurBehind();
        m_window.raise();
        m_window.activateWindow();
        m_window.terminalWidget()->setFocus();
        updateTrayAction();
    }

    void hideDropdown()
    {
        m_window.hide();
        updateTrayAction();
    }

    void toggle()
    {
        if (m_window.isVisible())
            hideDropdown();
        else
            showDropdown();
    }

    void shutdown()
    {
        m_shuttingDown = true;
        m_server.close();
        QLocalServer::removeServer(QLatin1String(kServerName));
    }

public Q_SLOTS:
    Q_SCRIPTABLE QString windowSizePercentages() const
    {
        return QStringLiteral("%1,%2").arg(m_options.widthPercent).arg(m_options.heightPercent);
    }

private:
    void resizeForArea(const QSize &available)
    {
        const int width = qBound(1, qRound(available.width() * m_options.widthPercent / 100.0),
                                 available.width());
        const int height = qBound(1, qRound(available.height() * m_options.heightPercent / 100.0),
                                  available.height());
        m_window.resize(width, height);
    }

    void configureTerminalWidget()
    {
        QTermWidget *terminal = m_window.terminalWidget();
        QString shellProgram = m_settings.value(QStringLiteral("shell_program")).toString().trimmed();
        if (shellProgram.isEmpty())
            shellProgram = qEnvironmentVariable("SHELL", QStringLiteral("/bin/sh"));
        terminal->setShellProgram(shellProgram);

        QStringList shellArgs = QProcess::splitCommand(
            m_settings.value(QStringLiteral("shell_args")).toString());
        shellArgs.append(m_options.shellArgs);
        terminal->setArgs(shellArgs);

        applyTerminalColorScheme(terminal);

        connect(terminal, &QTermWidget::titleChanged, this, [this, terminal] {
            // With auto-close disabled, QTermWidget reports session completion through this title.
            if (m_shuttingDown || m_restartPending
                || terminal->title() != QStringLiteral("This session is done. Finished"))
                return;
            m_restartPending = true;
            QTimer::singleShot(800, this, [this, terminal] {
                if (m_shuttingDown || m_window.terminalWidget() != terminal)
                    return;
                m_restartPending = false;
                m_window.replaceTerminalWidget();
                configureTerminalWidget();
            });
        });
        terminal->startShellProgram();
    }

    void applyTerminalColorScheme(QTermWidget *terminal)
    {
        QString colorScheme = m_settings.value(QStringLiteral("color_scheme"),
                                               QStringLiteral("system")).toString().trimmed();
        const QColor systemBackground = QGuiApplication::palette().color(QPalette::Window);
        const QString systemScheme = systemBackground.lightness() < 128
                                         ? QStringLiteral("Nord")
                                         : QStringLiteral("SolarizedLight");
        if (colorScheme.isEmpty()
            || colorScheme.compare(QStringLiteral("system"), Qt::CaseInsensitive) == 0) {
            colorScheme = systemScheme;
        }

        const QStringList availableColorSchemes = QTermWidget::availableColorSchemes();
        if (!availableColorSchemes.contains(colorScheme)) {
            qWarning() << "Unknown terminal color scheme:" << colorScheme;
            colorScheme = systemScheme;
        }
        if (!availableColorSchemes.contains(colorScheme)) {
            qWarning() << "QTermWidget's system-matched color scheme is unavailable.";
            return;
        }

        const QVariant backgroundValue =
            m_settings.value(QStringLiteral("background_color"), QStringLiteral("system"));
        const QStringList backgroundParts = backgroundValue.toStringList();
        const QString configuredBackground =
            (backgroundParts.size() == 3 ? backgroundParts.join(QLatin1Char(','))
                                         : backgroundValue.toString())
                .trimmed();
        QColor backgroundColor;
        const bool customBackground = !configuredBackground.isEmpty()
                                      && configuredBackground.compare(
                                             QStringLiteral("system"), Qt::CaseInsensitive) != 0;
        if (customBackground && !parseRgbColor(configuredBackground, &backgroundColor))
            qWarning() << "Invalid background_color; using the selected scheme background.";

        if (customBackground && backgroundColor.isValid()) {
            const QString customSchemePath = createCustomColorScheme(colorScheme, backgroundColor);
            if (customSchemePath.isEmpty()) {
                qWarning() << "Could not create the configured terminal background scheme.";
                terminal->setColorScheme(colorScheme);
            } else {
                terminal->setColorScheme(customSchemePath);
            }
        } else {
            terminal->setColorScheme(colorScheme);
        }
        terminal->setTerminalOpacity(m_backgroundOpacity);
    }

    static bool parseRgbColor(const QString &value, QColor *color)
    {
        const QString trimmed = value.trimmed();
        if (trimmed.startsWith(QLatin1Char('#'))) {
            if (trimmed.size() != 7)
                return false;
            *color = QColor(trimmed);
            return color->isValid();
        }

        const QStringList channels = trimmed.split(QLatin1Char(','));
        if (channels.size() != 3)
            return false;
        int red = 0;
        int green = 0;
        int blue = 0;
        bool redOk = false;
        bool greenOk = false;
        bool blueOk = false;
        red = channels.at(0).trimmed().toInt(&redOk);
        green = channels.at(1).trimmed().toInt(&greenOk);
        blue = channels.at(2).trimmed().toInt(&blueOk);
        if (!redOk || !greenOk || !blueOk || red < 0 || red > 255 || green < 0
            || green > 255 || blue < 0 || blue > 255)
            return false;
        *color = QColor(red, green, blue);
        return true;
    }

    static QString createCustomColorScheme(const QString &baseScheme, const QColor &background)
    {
        const QString relativePath =
            QStringLiteral("qtermwidget6/color-schemes/%1.colorscheme").arg(baseScheme);
        const QString basePath =
            QStandardPaths::locate(QStandardPaths::GenericDataLocation, relativePath);
        if (basePath.isEmpty()) {
            qWarning() << "Could not locate QTermWidget scheme:" << baseScheme;
            return {};
        }

        const QString cachePath = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        if (cachePath.isEmpty() || !QDir().mkpath(cachePath)) {
            qWarning() << "Could not create the KTerm color scheme cache.";
            return {};
        }
        const QByteArray hashInput = (baseScheme + background.name()).toUtf8();
        const QString hash = QString::fromLatin1(
            QCryptographicHash::hash(hashInput, QCryptographicHash::Sha256).toHex().left(16));
        const QString filePath =
            QDir(cachePath).filePath(QStringLiteral("kterm-%1.colorscheme").arg(hash));

        QSettings source(basePath, QSettings::IniFormat);
        source.sync();
        if (source.status() != QSettings::NoError) {
            qWarning() << "Could not read QTermWidget scheme:" << basePath;
            return {};
        }
        QSettings output(filePath, QSettings::IniFormat);
        for (const QString &key : source.allKeys())
            output.setValue(key, source.value(key));
        output.setValue(QStringLiteral("Description"), QStringLiteral("KTerm"));
        output.setValue(QStringLiteral("Opacity"), 1.0);
        const QStringList rgb{QString::number(background.red()),
                              QString::number(background.green()),
                              QString::number(background.blue())};
        output.setValue(QStringLiteral("Background/Color"), rgb);
        output.setValue(QStringLiteral("BackgroundIntense/Color"), rgb);
        output.sync();
        if (output.status() != QSettings::NoError) {
            qWarning() << "Could not write KTerm's custom terminal scheme.";
            QFile::remove(filePath);
            return {};
        }
        return filePath;
    }

    void applyBlurBehind()
    {
        QWindow *windowHandle = m_window.windowHandle();
        if (windowHandle == nullptr)
            return;
        const bool shouldBlur = m_blurEnabled && m_backgroundOpacity < 1.0;
        if (shouldBlur && !KWindowEffects::isEffectAvailable(KWindowEffects::BlurBehind)) {
            if (!m_blurWarningShown) {
                qWarning() << "The window manager does not support blur behind.";
                m_blurWarningShown = true;
            }
            KWindowEffects::enableBlurBehind(windowHandle, false);
            return;
        }
        KWindowEffects::enableBlurBehind(windowHandle, shouldBlur);
    }

    void handleCommand(const QString &command)
    {
        const QStringList parts = QProcess::splitCommand(command);
        if (parts.isEmpty())
            return;
        for (qsizetype i = 1; i + 1 < parts.size(); i += 2) {
            int percent = 0;
            if (parts.at(i) == QStringLiteral("--width")
                && validPercent(parts.at(i + 1), &percent)) {
                m_options.widthPercent = percent;
            } else if (parts.at(i) == QStringLiteral("--height")
                       && validPercent(parts.at(i + 1), &percent)) {
                m_options.heightPercent = percent;
            } else {
                qWarning() << "Ignoring invalid IPC option:" << parts.at(i);
            }
        }
        if (parts.first() == QStringLiteral("TOGGLE"))
            toggle();
        else if (parts.first() == QStringLiteral("SHOW"))
            showDropdown();
        else if (parts.first() == QStringLiteral("HIDE"))
            hideDropdown();
        else if (parts.first() == QStringLiteral("QUIT"))
            QCoreApplication::quit();
    }

    void acceptConnections()
    {
        while (QLocalSocket *socket = m_server.nextPendingConnection()) {
            connect(socket, &QLocalSocket::readyRead, this, [this, socket] {
                QByteArray pending = socket->property("pendingCommand").toByteArray();
                pending.append(socket->readAll());
                qsizetype newline = -1;
                while ((newline = pending.indexOf('\n')) >= 0) {
                    handleCommand(QString::fromUtf8(pending.first(newline)).trimmed());
                    pending.remove(0, newline + 1);
                }
                socket->setProperty("pendingCommand", pending);
            });
            connect(socket, &QLocalSocket::disconnected, this, [this, socket] {
                QByteArray pending = socket->property("pendingCommand").toByteArray();
                pending.append(socket->readAll());
                if (!pending.isEmpty())
                    handleCommand(QString::fromUtf8(pending).trimmed());
                socket->deleteLater();
            });
        }
    }

    void updateTrayAction()
    {
        m_toggleAction->setText(m_window.isVisible()
                                    ? QStringLiteral("Hide Terminal")
                                    : QStringLiteral("Show Terminal"));
    }

    Options m_options;
    QSettings m_settings;
    bool m_autoHide = true;
    QLocalServer m_server;
    DropdownWindow m_window;
    qreal m_backgroundOpacity = 1.0;
    bool m_blurEnabled = false;
    bool m_blurWarningShown = false;
    QSystemTrayIcon m_tray;
    QAction *m_toggleAction = nullptr;
    QAction *m_autoHideAction = nullptr;
    bool m_shuttingDown = false;
    bool m_restartPending = false;
};

} // namespace

int main(int argc, char *argv[])
{
    QStringList arguments;
    for (int i = 0; i < argc; ++i)
        arguments.append(QString::fromLocal8Bit(argv[i]));

    const int separator = arguments.indexOf(QStringLiteral("--"));
    QStringList shellArgs;
    QStringList appArguments = arguments;
    if (separator >= 0) {
        shellArgs = arguments.mid(separator + 1);
        appArguments = arguments.mid(0, separator);
    }

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("A KDE dropdown terminal using an embedded Qt terminal."));
    parser.addHelpOption();
    const QCommandLineOption versionOption({QStringLiteral("version"), QStringLiteral("v")},
                                           QStringLiteral("Display version information."));
    const QCommandLineOption toggleOption(QStringLiteral("toggle"), QStringLiteral("Toggle the terminal."));
    const QCommandLineOption showOption(QStringLiteral("show"), QStringLiteral("Show the terminal."));
    const QCommandLineOption hideOption(QStringLiteral("hide"), QStringLiteral("Hide the terminal."));
    const QCommandLineOption quitOption(QStringLiteral("quit"), QStringLiteral("Quit the running instance."));
    const QCommandLineOption widthOption(QStringLiteral("width"), QStringLiteral("Window width as a percent."),
                                         QStringLiteral("percent"));
    const QCommandLineOption heightOption(QStringLiteral("height"), QStringLiteral("Window height as a percent."),
                                          QStringLiteral("percent"));
    parser.addOptions({versionOption, toggleOption, showOption, hideOption, quitOption,
                       widthOption, heightOption});
    if (!parser.parse(appArguments)) {
        qCritical().noquote() << parser.errorText();
        return 2;
    }
    if (parser.isSet(QStringLiteral("help")))
        parser.showHelp();
    if (parser.isSet(versionOption)) {
        QTextStream(stdout) << "kterm " << KTERM_VERSION << Qt::endl;
        return 0;
    }

    const int commandCount = parser.isSet(toggleOption) + parser.isSet(showOption)
                             + parser.isSet(hideOption) + parser.isSet(quitOption);
    if (commandCount > 1) {
        qCritical() << "Use only one of --toggle, --show, --hide, or --quit.";
        return 2;
    }

    Options options;
    options.shellArgs = shellArgs;
    if (parser.isSet(showOption))
        options.command = Command::Show;
    else if (parser.isSet(hideOption))
        options.command = Command::Hide;
    else if (parser.isSet(quitOption))
        options.command = Command::Quit;
    else
        options.command = Command::Toggle;

    if (parser.isSet(widthOption) && !validPercent(parser.value(widthOption), &options.widthPercent)) {
        qCritical() << "--width must be between 10 and 100.";
        return 2;
    }
    options.widthSpecified = parser.isSet(widthOption);
    if (parser.isSet(heightOption) && !validPercent(parser.value(heightOption), &options.heightPercent)) {
        qCritical() << "--height must be between 10 and 100.";
        return 2;
    }
    options.heightSpecified = parser.isSet(heightOption);

    QStringList ipcParts{options.command == Command::Show   ? QStringLiteral("SHOW")
                             : options.command == Command::Hide ? QStringLiteral("HIDE")
                             : options.command == Command::Quit ? QStringLiteral("QUIT")
                                                                : QStringLiteral("TOGGLE")};
    if (options.widthSpecified)
        ipcParts << QStringLiteral("--width") << QString::number(options.widthPercent);
    if (options.heightSpecified)
        ipcParts << QStringLiteral("--height") << QString::number(options.heightPercent);
    const IpcResult ipcResult = sendCommand(ipcParts.join(QLatin1Char(' ')));
    if (ipcResult == IpcResult::Sent)
        return 0;
    if (ipcResult == IpcResult::Failed)
        return 1;
    if (options.command == Command::Quit)
        return 0;

    QLocalServer::removeServer(QLatin1String(kServerName));
    std::vector<QByteArray> appArgumentStorage;
    std::vector<char *> appArgv;
    appArgumentStorage.reserve(static_cast<size_t>(appArguments.size()));
    appArgv.reserve(static_cast<size_t>(appArguments.size()) + 1);
    for (const QString &argument : appArguments)
        appArgumentStorage.push_back(argument.toLocal8Bit());
    for (QByteArray &argument : appArgumentStorage)
        appArgv.push_back(argument.data());
    appArgv.push_back(nullptr);
    int appArgc = static_cast<int>(appArguments.size());
    QApplication app(appArgc, appArgv.data());
    QCoreApplication::setApplicationName(QLatin1String(kAppName));
    QCoreApplication::setOrganizationName(QLatin1String(kAppName));
    app.setQuitOnLastWindowClosed(false);
    app.setDesktopFileName(QLatin1String(kAppName));

    bool startVisible = true;
    if (options.command == Command::Hide)
        startVisible = false;

    auto *application = new Application(options, startVisible);
    if (!application->listen()) {
        delete application;
        return sendCommand(ipcParts.join(QLatin1Char(' '))) == IpcResult::Sent ? 0 : 1;
    }
    QObject::connect(&app, &QCoreApplication::aboutToQuit, application, [application] {
        application->shutdown();
    });
    const int result = app.exec();
    delete application;
    return result;
}

#include "main.moc"
