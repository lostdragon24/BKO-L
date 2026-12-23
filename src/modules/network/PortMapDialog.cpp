#include "PortMapDialog.h"

#include "database/db_utils.h"
#include "database/databasemanager.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPrinter>
#include <QPrintPreviewDialog>
#include <QPushButton>
#include <QTableWidget>
#include <QTextDocument>
#include <QVBoxLayout>
#include "database/dbquery.h"

namespace {

QString htmlEscape(const QString &value)
{
    QString s = value;
    s.replace(QLatin1Char('&'), QLatin1String("&amp;"));
    s.replace(QLatin1Char('<'), QLatin1String("&lt;"));
    s.replace(QLatin1Char('>'), QLatin1String("&gt;"));
    return s;
}

} // namespace

PortMapDialog::PortMapDialog(QWidget *parent, const QString &commutatorId,
                             const QString &commutatorTitle)
    : QDialog(parent), m_commutatorId(commutatorId), m_commutatorTitle(commutatorTitle)
{
    setWindowTitle(QStringLiteral("Карта портов коммутатора"));
    resize(780, 560);

    setupUi();
    loadData();
}

void PortMapDialog::setupUi()
{
    auto *layout = new QVBoxLayout(this);

    auto *title = new QLabel(this);
    title->setText(QStringLiteral("%1")
                       .arg(htmlEscape(m_commutatorTitle.isEmpty()
                                           ? QStringLiteral("Коммутатор не выбран")
                                           : m_commutatorTitle)));
    title->setTextFormat(Qt::RichText);
    title->setWordWrap(true);
    layout->addWidget(title);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(5);
    m_table->setHorizontalHeaderLabels({
        QStringLiteral("Порт"),
        QStringLiteral("Состояние"),
        QStringLiteral("Линия"),
        QStringLiteral("СВТ"),
        QStringLiteral("Рабочее место")});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    layout->addWidget(m_table, 1);

    m_summary = new QLabel(this);
    m_summary->setWordWrap(true);
    layout->addWidget(m_summary);

    auto *buttons = new QHBoxLayout();
    m_btnPrint = new QPushButton(QStringLiteral("Печать"), this);
    auto *closeBtn = new QPushButton(QStringLiteral("Закрыть"), this);
    buttons->addStretch();
    buttons->addWidget(m_btnPrint);
    buttons->addWidget(closeBtn);
    layout->addLayout(buttons);

    connect(m_btnPrint, &QPushButton::clicked, this, &PortMapDialog::print);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
}

void PortMapDialog::loadData()
{
    m_table->setRowCount(0);
    m_totalPorts = 0;
    m_usedPorts = 0;

    if (m_commutatorId.isEmpty()) {
        m_summary->setText(QStringLiteral("Коммутатор не выбран."));
        m_btnPrint->setEnabled(false);
        return;
    }

    DbQuery q = dbu::select(
        QStringLiteral(
            "SELECT c.commutator_port, c.line_id, "
            // Этап 21 п.6: СВТ показываем сетевым именем/псевдонимом
            "COALESCE(NULLIF(TRIM(e.alias), ''), NULLIF(e.network_name, ''), "
            "NULLIF(TRIM(COALESCE(e.inventory_number, '') || ' ' "
            "|| COALESCE(e.model, '')), '')) "
            "FROM cable_journal c "
            "LEFT JOIN equipment e ON e.id = c.equipment_id "
            "WHERE c.commutator_id = ? AND COALESCE(c.is_active, 1) = 1 "
            "AND TRIM(COALESCE(c.commutator_port, '')) <> '' "
            "ORDER BY c.line_id COLLATE NOCASE"),
        {m_commutatorId});

    // port -> список занявших его линий
    struct Occupant { QString line; QString svt; };
    QMap<QString, QList<Occupant>> occupied;
    int maxNumeric = 0;
    while (q.next()) {
        const QString port = q.value(0).toString().trimmed();
        occupied[port].append({q.value(1).toString(), q.value(2).toString()});
        bool ok = false;
        const int number = port.toInt(&ok);
        if (ok && number > maxNumeric)
            maxNumeric = number;
    }

    m_usedPorts = occupied.size();
    // Оценка общего числа портов: максимум занятого номера, но не меньше 24.
    m_totalPorts = maxNumeric > 0 ? qMax(maxNumeric, 24) : 0;

    int conflicts = 0;
    for (auto it = occupied.constBegin(); it != occupied.constEnd(); ++it) {
        if (it.value().size() > 1)
            ++conflicts;
    }

    QList<QString> orderedPorts;
    for (int i = 1; i <= m_totalPorts; ++i)
        orderedPorts.append(QString::number(i));
    // Нечисловые порты (Gi1/0/1 и т.п.) добавляем в конец.
    for (auto it = occupied.constBegin(); it != occupied.constEnd(); ++it) {
        bool ok = false;
        it.key().toInt(&ok);
        if (!ok)
            orderedPorts.append(it.key());
    }

    int row = 0;
    for (const QString &port : orderedPorts) {
        const bool isOccupied = occupied.contains(port);
        const QList<Occupant> &who = occupied.value(port);

        m_table->insertRow(row);

        auto *portItem = new QTableWidgetItem(port);
        auto *stateItem = new QTableWidgetItem(isOccupied
                                                   ? (who.size() > 1 ? QStringLiteral("КОНФЛИКТ")
                                                                     : QStringLiteral("занят"))
                                                   : QStringLiteral("свободен"));

        QString lines, svts;
        if (isOccupied) {
            QStringList lineList, svtList;
            for (const Occupant &o : who) {
                lineList << o.line;
                if (!o.svt.trimmed().isEmpty())
                    svtList << o.svt;
            }
            lines = lineList.join(QStringLiteral(", "));
            svts = svtList.join(QStringLiteral(", "));
        }

        QList<QTableWidgetItem *> items = {
            portItem, stateItem,
            new QTableWidgetItem(lines),
            new QTableWidgetItem(svts),
            new QTableWidgetItem(QString())};

        for (int col = 0; col < items.size(); ++col) {
            if (isOccupied) {
                if (who.size() > 1) {
                    items[col]->setForeground(QBrush(QColor(200, 0, 0)));
                } else {
                    items[col]->setBackground(QBrush(QColor(255, 235, 205)));
                }
            } else {
                items[col]->setForeground(QBrush(QColor(0, 130, 0)));
            }
            m_table->setItem(row, col, items[col]);
        }
        ++row;
    }

    m_table->resizeColumnsToContents();
    if (m_table->columnCount() > 0 && m_table->columnWidth(0) > 80)
        m_table->setColumnWidth(0, 80);

    const int freePorts = m_totalPorts > 0 ? qMax(0, m_totalPorts - m_usedPorts) : 0;
    m_summary->setText(
        QStringLiteral("Портов всего (оценка): %1 · Занято: %2 · Свободно: %3 · "
                       "Конфликтов (порт занят несколькими линиями): %4")
            .arg(m_totalPorts)
            .arg(m_usedPorts)
            .arg(freePorts)
            .arg(conflicts));
}

QString PortMapDialog::buildHtml() const
{
    QString html;
    html += QStringLiteral("<h2>Карта портов коммутатора</h2>");
    html += QStringLiteral("<p><b>Коммутатор:</b> %1</p>").arg(htmlEscape(m_commutatorTitle));
    html += QStringLiteral("<p>%1</p>").arg(htmlEscape(m_summary->text()));
    html += QStringLiteral("<table border='1' cellspacing='0' cellpadding='4' width='100%'>");
    html += QStringLiteral("<tr><th>Порт</th><th>Состояние</th><th>Линия</th>"
                           "<th>СВТ</th></tr>");
    for (int row = 0; row < m_table->rowCount(); ++row) {
        html += QStringLiteral("<tr>");
        for (int col = 0; col < 4; ++col) {
            QTableWidgetItem *item = m_table->item(row, col);
            const QString text = item ? htmlEscape(item->text()) : QString();
            if (col == 1 && text == QStringLiteral("КОНФЛИКТ"))
                html += QStringLiteral("<td><b><font color='#c00000'>%1</font></b></td>").arg(text);
            else
                html += QStringLiteral("<td>%1</td>").arg(text);
        }
        html += QStringLiteral("</tr>");
    }
    html += QStringLiteral("</table>");
    return html;
}

void PortMapDialog::print()
{
    QTextDocument doc;
    doc.setHtml(buildHtml());

    QPrinter printer(QPrinter::HighResolution);
    QPrintPreviewDialog preview(&printer, this);
    preview.setWindowTitle(QStringLiteral("Печать карты портов"));
    connect(&preview, &QPrintPreviewDialog::paintRequested, this,
            [&doc](QPrinter *p) { doc.print(p); });
    preview.exec();
}
