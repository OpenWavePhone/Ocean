#pragma once

#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QRectF>
#include <QTimer>
#include <qpa/qplatforminputcontext.h>
#include <qpa/qplatforminputcontextplugin_p.h>

class DropletInput final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool open READ isOpen NOTIFY openChanged)
    Q_PROPERTY(bool numeric READ isNumeric NOTIFY fieldChanged)
    Q_PROPERTY(QQuickItem *field READ field NOTIFY fieldChanged)
    Q_PROPERTY(QRectF cursor READ cursor NOTIFY cursorChanged)
    Q_PROPERTY(bool remote READ isRemote NOTIFY fieldChanged)

public:
    static DropletInput *instance();
    static void selectInputMethod();
    static void restoreEnvironment();

    bool isOpen() const { return m_open; }
    bool isRemote() const { return m_remote; }
    bool isNumeric() const { return m_remote ? m_remoteNumeric : m_numeric; }
    QQuickItem *field() const;
    QRectF cursor() const { return m_remote ? QRectF() : m_cursor; }
    QRectF keyboardRect() const { return m_open ? m_keyboard : QRectF(); }
    Qt::InputMethodHints hints() const;
    QString surroundingText(int *cursor, int *anchor) const;
    void preedit(const QString &text);
    void deleteSurrounding(int index, int length);

    void setFocusObject(QObject *object);
    void update(Qt::InputMethodQueries queries);
    void request(bool wanted);
    void release();

    Q_INVOKABLE void commit(const QString &text);
    Q_INVOKABLE void press(int key);
    Q_INVOKABLE void dismiss();
    Q_INVOKABLE void setKeyboardRect(const QRectF &rect);
    // phone is a number with the characters that can be dialled, such as the plus sign
    Q_INVOKABLE void setRemoteField(bool active, bool numeric, bool secret, bool phone = false);

signals:
    void openChanged();
    void fieldChanged();
    void cursorChanged();
    void keyboardRectChanged();
    void stateChanged();
    void remoteCommit(const QString &text);
    void remotePreedit(const QString &text);
    void remoteDelete(int before, int after);
    void remoteKey(int key);
    void remoteDismissed();

private:
    explicit DropletInput(QObject *parent = nullptr);
    bool accepts() const;
    void evaluate();
    void apply(bool open);
    void inspect();

    QPointer<QObject> m_focus;
    QTimer m_release;
    QRectF m_cursor;
    QRectF m_keyboard;
    Qt::InputMethodHints m_hints;
    bool m_wanted = false;
    bool m_open = false;
    bool m_numeric = false;
    bool m_hadCursor = false;
    bool m_left = false;
    bool m_remote = false;
    bool m_remoteNumeric = false;
    bool m_remotePhone = false;
    bool m_remoteSecret = false;
};

class DropletInputContext final : public QPlatformInputContext
{
    Q_OBJECT

public:
    DropletInputContext();
    bool isValid() const override { return true; }
    void setFocusObject(QObject *object) override;
    void update(Qt::InputMethodQueries queries) override;
    void showInputPanel() override;
    void hideInputPanel() override;
    bool isInputPanelVisible() const override;
    QRectF keyboardRect() const override;
};

class DropletInputContextPlugin final : public QPlatformInputContextPlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QPlatformInputContextFactoryInterface_iid FILE "droplet.json")

public:
    QPlatformInputContext *create(const QString &key, const QStringList &parameters) override;
};
