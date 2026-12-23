#include "noteswidget.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QDate>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QFont>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QVariant>
#include "database/dbquery.h"

namespace {

QDate displayDate(const QVariant &value)
{
    const QDate date = QDate::fromString(value.toString(), Qt::ISODate);
    return date.isValid() ? date : QDate();
}

class NoteDialog : public QDialog
{
public:
    NoteDialog(const QString &equipmentId,
               const QString &noteId = QString(),
               QWidget *parent = nullptr)
        : QDialog(parent)
        , m_equipmentId(equipmentId)
        , m_id(noteId)
    {
        setupUi();
        if (!m_id.isEmpty())
            loadData();
    }

    QString savedId() const { return m_id; }

private:
    void setupUi()
    {
        setWindowTitle(m_id.isEmpty() ? QStringLiteral("Добавление заметки")
                                      : QStringLiteral("Редактирование заметки"));
        resize(520, 360);

        m_number = new QLineEdit(this);
        m_number->setPlaceholderText(QStringLiteral("№ заметки"));

        m_date = new QDateEdit(QDate::currentDate(), this);
        m_date->setCalendarPopup(true);
        m_date->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
        m_date->setDate(QDate::currentDate());

        m_author = new QLineEdit(this);
        m_author->setText(DatabaseManager::instance().currentUserLogin());

        m_text = new QPlainTextEdit(this);
        m_text->setPlaceholderText(QStringLiteral("Текст заметки"));

        auto *form = new QFormLayout;
        form->setLabelAlignment(Qt::AlignRight);
        form->addRow(QStringLiteral("№ заметки:"), m_number);
        form->addRow(QStringLiteral("Дата:"), m_date);
        form->addRow(QStringLiteral("Автор:"), m_author);
        form->addRow(QStringLiteral("Текст:"), m_text);

        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel,
                                             this);
        buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("Сохранить"));
        buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
        connect(buttons, &QDialogButtonBox::accepted, this, &NoteDialog::save);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

        auto *layout = new QVBoxLayout(this);
        layout->addLayout(form);
        layout->addWidget(buttons);
    }

    void loadData()
    {
        DbQuery q = dbu::select("SELECT date, author, text, number FROM notes WHERE id = ?",
                                  {m_id});
        if (!q.next())
            return;
        const QDate date = displayDate(q.value(0));
        if (date.isValid())
            m_date->setDate(date);
        m_author->setText(q.value(1).toString());
        m_text->setPlainText(q.value(2).toString());
        m_number->setText(q.value(3).toString());
    }

    void save()
    {
        if (m_equipmentId.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("Проверка"),
                                 QStringLiteral("Не выбрано оборудование."));
            return;
        }
        const QString text = m_text->toPlainText().trimmed();
        if (text.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("Проверка"),
                                 QStringLiteral("Введите текст заметки."));
            m_text->setFocus();
            return;
        }

        const QString date = m_date->date().toString(Qt::ISODate);
        const QString author = m_author->text().trimmed();
        const QVariant number = m_number->text().trimmed().isEmpty()
                                    ? QVariant()
                                    : QVariant(m_number->text().trimmed());

        bool ok = false;
        if (m_id.isEmpty()) {
            m_id = dbu::uuid();
            ok = dbu::execute(
                "INSERT INTO notes (id, equipment_id, date, author, text, number, created_at) "
                "VALUES (?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)",
                {m_id, m_equipmentId, date, author, text, number});
            if (ok) {
                DatabaseManager::instance().logAction(
                    QStringLiteral("create"), QStringLiteral("note"), m_id,
                    QStringLiteral("Добавлена заметка"));
            }
        } else {
            ok = dbu::execute(
                "UPDATE notes SET date = ?, author = ?, text = ?, number = ? WHERE id = ?",
                {date, author, text, number, m_id});
            if (ok) {
                DatabaseManager::instance().logAction(
                    QStringLiteral("update"), QStringLiteral("note"), m_id,
                    QStringLiteral("Изменена заметка"));
            }
        }

        if (!ok) {
            dbu::showError(this, QStringLiteral("Не удалось сохранить заметку."));
            return;
        }
        accept();
    }

    QString m_equipmentId;
    QString m_id;

    QDateEdit      *m_date = nullptr;
    QLineEdit      *m_author = nullptr;
    QLineEdit      *m_number = nullptr;
    QPlainTextEdit *m_text = nullptr;
};

} // namespace

NotesWidget::NotesWidget(QWidget *parent)
    : QWidget(parent)
{
    setupUi();
    updateButtons();
}

void NotesWidget::setupUi()
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);

    m_contextLabel = new QLabel(QStringLiteral("Заметки"), this);
    QFont titleFont = m_contextLabel->font();
    titleFont.setBold(true);
    m_contextLabel->setFont(titleFont);

    m_addButton = new QPushButton(QStringLiteral("Добавить"), this);
    m_editButton = new QPushButton(QStringLiteral("Изменить"), this);
    m_deleteButton = new QPushButton(QStringLiteral("Удалить"), this);

    auto *headerLayout = new QHBoxLayout;
    headerLayout->addWidget(m_contextLabel);
    headerLayout->addStretch();
    headerLayout->addWidget(m_addButton);
    headerLayout->addWidget(m_editButton);
    headerLayout->addWidget(m_deleteButton);
    layout->addLayout(headerLayout);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(4);
    m_table->setHorizontalHeaderLabels({ QStringLiteral("Дата"), QStringLiteral("№"),
                                         QStringLiteral("Автор"),
                                         QStringLiteral("Текст") });
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->setWordWrap(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    layout->addWidget(m_table, 1);

    m_emptyLabel = new QLabel(this);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setStyleSheet(QStringLiteral("color: #777; padding: 8px;"));
    layout->addWidget(m_emptyLabel);

    connect(m_addButton, &QPushButton::clicked, this, &NotesWidget::addNote);
    connect(m_editButton, &QPushButton::clicked, this, &NotesWidget::editNote);
    connect(m_deleteButton, &QPushButton::clicked, this, &NotesWidget::removeNote);
    connect(m_table, &QTableWidget::itemSelectionChanged,
            this, &NotesWidget::updateButtons);
    connect(m_table, &QTableWidget::itemDoubleClicked,
            this, [this](QTableWidgetItem *) { editNote(); });
}

void NotesWidget::setEquipmentId(const QString &id)
{
    m_equipmentId = id;
    updateButtons();
}

QString NotesWidget::selectedId() const
{
    const QList<QTableWidgetItem *> selected = m_table->selectedItems();
    if (selected.isEmpty())
        return QString();
    const QTableWidgetItem *item = m_table->item(selected.first()->row(), 0);
    return item ? item->data(Qt::UserRole).toString() : QString();
}

void NotesWidget::updateButtons()
{
    DatabaseManager &db = DatabaseManager::instance();
    const bool hasEquipment = !m_equipmentId.isEmpty();
    const bool hasSelection = !selectedId().isEmpty();
    const bool canAdd = db.hasPermission(QStringLiteral("notes_add"));
    const bool canDelete = db.hasPermission(QStringLiteral("notes_del"));
    m_addButton->setEnabled(hasEquipment && canAdd);
    m_editButton->setEnabled(hasEquipment && hasSelection && canAdd);
    m_deleteButton->setEnabled(hasEquipment && hasSelection && canDelete);
}

bool NotesWidget::requirePermission(const QString &key)
{
    DatabaseManager &db = DatabaseManager::instance();
    if (db.hasPermission(key))
        return true;

    db.logAction(QStringLiteral("access_denied"), QStringLiteral("permission"), key,
                 QStringLiteral("Отказано в доступе: %1 (NotesWidget)").arg(key));
    QMessageBox::warning(this, QStringLiteral("Доступ запрещён"),
        QStringLiteral("Недостаточно прав для выполнения этого действия.\n\n"
                       "Обратитесь к администратору."));
    return false;
}

void NotesWidget::loadData()
{
    m_table->setRowCount(0);

    if (m_equipmentId.isEmpty()) {
        m_contextLabel->setText(QStringLiteral("Заметки: оборудование не выбрано"));
        m_emptyLabel->setText(QStringLiteral("Оборудование не выбрано."));
        m_emptyLabel->setVisible(true);
        updateButtons();
        return;
    }

    const QVariant name = dbu::scalar(
        "SELECT COALESCE(NULLIF(inventory_number, ''), NULLIF(network_name, ''), "
        "NULLIF(model, ''), id) FROM equipment WHERE id = ?", {m_equipmentId});
    m_contextLabel->setText(
        QStringLiteral("Заметки: %1").arg(name.isValid() ? name.toString() : m_equipmentId));

    DbQuery q = dbu::select(
        "SELECT id, date, author, text, number FROM notes WHERE equipment_id = ? "
        "ORDER BY date DESC, created_at DESC", {m_equipmentId});
    while (q.next()) {
        const int row = m_table->rowCount();
        m_table->insertRow(row);

        auto *dateItem = new QTableWidgetItem;
        dateItem->setData(Qt::UserRole, q.value(0).toString());
        const QDate date = displayDate(q.value(1));
        dateItem->setText(date.isValid() ? date.toString(QStringLiteral("dd.MM.yyyy"))
                                         : QString());
        m_table->setItem(row, 0, dateItem);
        m_table->setItem(row, 1, new QTableWidgetItem(q.value(4).toString()));
        m_table->setItem(row, 2, new QTableWidgetItem(q.value(2).toString()));
        m_table->setItem(row, 3, new QTableWidgetItem(q.value(3).toString()));
    }

    m_emptyLabel->setText(QStringLiteral("Заметок пока нет."));
    m_emptyLabel->setVisible(m_table->rowCount() == 0);
    updateButtons();
    m_table->resizeRowsToContents();
}

void NotesWidget::addNote()
{
    if (m_equipmentId.isEmpty())
        return;
    if (!requirePermission(QStringLiteral("notes_add")))
        return;
    NoteDialog dialog(m_equipmentId, QString(), this);
    if (dialog.exec() == QDialog::Accepted)
        loadData();
}

void NotesWidget::editNote()
{
    const QString id = selectedId();
    if (id.isEmpty())
        return;
    if (!requirePermission(QStringLiteral("notes_add")))
        return;
    NoteDialog dialog(m_equipmentId, id, this);
    if (dialog.exec() == QDialog::Accepted)
        loadData();
}

void NotesWidget::removeNote()
{
    const QString id = selectedId();
    if (id.isEmpty())
        return;
    if (!requirePermission(QStringLiteral("notes_del")))
        return;

    const auto answer = QMessageBox::question(
        this, QStringLiteral("Удаление заметки"),
        QStringLiteral("Удалить выбранную заметку?"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    if (!dbu::execute("DELETE FROM notes WHERE id = ?", {id})) {
        dbu::showError(this, QStringLiteral("Не удалось удалить заметку."));
        return;
    }
    DatabaseManager::instance().logAction(
        QStringLiteral("delete"), QStringLiteral("note"), id,
        QStringLiteral("Удалена заметка"));
    loadData();
}

void NotesWidget::saveData()
{
    // Изменения сохраняются в диалогах.
}
