#pragma once

#include <QImage>
#include <QJSValue>
#include <QObject>
#include <QObjectList>
#include <QVariantList>
#include <memory>

class QQuickWindow;

// One application window, as phoc lists it. phoc doesn't say which process it belongs to, only the name that the
// window gave itself.
class PhocToplevel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString appId READ appId NOTIFY appIdChanged)
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(bool activated READ isActivated NOTIFY stateChanged)
    Q_PROPERTY(bool minimized READ isMinimized NOTIFY stateChanged)
    Q_PROPERTY(bool fullscreen READ isFullscreen NOTIFY stateChanged)

public:
    ~PhocToplevel() override;

    QString appId() const { return m_appId; }
    QString title() const { return m_title; }
    bool isActivated() const { return m_activated; }
    bool isMinimized() const { return m_minimized; }
    bool isFullscreen() const { return m_fullscreen; }
    Q_INVOKABLE void activate();

signals:
    void appIdChanged();
    void titleChanged();
    void stateChanged();
    void closed();

private:
    friend class PhocLink;
    struct Handle;
    PhocToplevel();
    std::unique_ptr<Handle> m_handle;
    QString m_appId;
    QString m_title;
    bool m_activated = false;
    bool m_minimized = false;
    bool m_fullscreen = false;
};

// Ocean as the shell of phoc: phoc draws the windows of the applications, and Ocean's own window lies over all of them
// and is transparent where an application is in front.
class PhocLink : public QObject
{
    Q_OBJECT
    // Pixels for each unit of the shell's window.
    Q_PROPERTY(qreal windowScale READ windowScale NOTIFY windowScaleChanged)
    // How far everything on the screen is turned, in degrees to the right: 0 with the phone upright, 90 or -90.
    Q_PROPERTY(int angle READ angle NOTIFY angleChanged)

public:
    explicit PhocLink(QObject *parent = nullptr);
    ~PhocLink() override;

    // Connects to phoc, after QGuiApplication has been created. Returns what is missing, or an empty string.
    QString start();
    // Opens the socket that applications connect to. phoc hides the functions that are only meant for a shell, such
    // as pictures of the screen and made-up key presses, from everything that comes in through it.
    QString openApplicationSocket(const QString &name);
    // Puts the shell's window over everything else. Before it is shown for the first time.
    bool attach(QQuickWindow *window);
    qreal windowScale() const;
    int angle() const;

    // The windows that are open already. After a restart, phoc lists them before the shell can listen.
    Q_INVOKABLE QObjectList windows() const;

    // Which parts of the shell's window take touches, in the window's coordinates; everything else reaches the
    // application below.
    Q_INVOKABLE void setTouchAreas(bool everywhere, const QVariantList &areas);
    // Whether keys go to the shell instead of the application.
    Q_INVOKABLE void setKeyboardFocus(bool wanted);
    // Room that applications leave free at the top and at the bottom of the screen.
    Q_INVOKABLE void reserve(int top, int bottom);

    // Turns the screen. angleChanged() tells when it has happened, and the shell's window gets its new size around then.
    Q_INVOKABLE void turn(int angle);

    // Whether phoc may animate what it does itself, such as turning the screen.
    Q_INVOKABLE void setAnimations(bool wanted);

    // Call `done` with a QImage, which is null when there is no picture.
    Q_INVOKABLE void takePicture(PhocToplevel *window, int maxWidth, int maxHeight, const QJSValue &done);
    Q_INVOKABLE void takeScreenshot(const QJSValue &done);

    // The text field of the application in front.
    Q_INVOKABLE void commitText(const QString &text);
    Q_INVOKABLE void preeditText(const QString &text);
    Q_INVOKABLE void deleteText(int before, int after);
    // Takes over what an application has copied, before the application sleeps.
    Q_INVOKABLE void keepClipboard();
    // A key that has no text, such as Qt::Key_Backspace or Qt::Key_Back.
    Q_INVOKABLE void pressKey(int key);

signals:
    void windowOpened(PhocToplevel *window);
    void textFieldChanged(bool active, bool numeric, bool secret, bool phone);
    // The side buttons, which reach the shell whichever application is in front.
    void phoneKey(int key, bool pressed);
    void windowScaleChanged();
    void angleChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct Private;
    std::unique_ptr<Private> d;
};
