#include "printpreview.h"

#include <QCoreApplication>
#include <QDate>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QMargins>
#include <QMessageBox>
#include <QPageLayout>
#include <QPageSize>
#include <QPrintDialog>
#include <QPrintPreviewWidget>
#include <QPrinter>
#include <QPushButton>
#include <QTextDocument>
#include <QVBoxLayout>

// ---------------------------------------------------------------------
// Вспомогательные утилиты имён файлов
// ---------------------------------------------------------------------
namespace {

/** Безопасный фрагмент имени файла: буквы/цифры/дефис/подчерк. */
inline QString safeFileNamePart(const QString &input)
{
    QString out;
    for (const QChar &ch : input) {
        if (ch.isLetterOrNumber() || ch == QLatin1Char('_')
            || ch == QLatin1Char('-'))
            out += ch;
        else if (ch == QLatin1Char(' '))
            out += QLatin1Char('_');
        // прочие символы (/, :, ?, кавычки и т.п.) пропускаются
    }
    if (out.isEmpty())
        return QStringLiteral("документ");
    return out;
}

/** Поля страницы (мм) для печати/PDF. */
inline QMarginsF printMarginsMm(double mm)
{
    return QMarginsF(mm, mm, mm, mm);
}

} // namespace

PrintPreviewDialog::PrintPreviewDialog(const QString &title,
                                       const QString &html,
                                       QWidget *parent)
    : QDialog(parent)
    , m_html(html)
{
    setWindowTitle(title);
    resize(880, 720);
    setObjectName(QStringLiteral("PrintPreviewDialog"));

    m_document = new QTextDocument(this);
    m_document->setHtml(html);

    m_printer = new QPrinter(QPrinter::HighResolution);
    m_printer->setPageSize(QPageSize(QPageSize::A4));
    m_printer->setPageMargins(printMarginsMm(15), QPageLayout::Millimeter);

    m_preview = new QPrintPreviewWidget(m_printer, this);
    connect(m_preview, &QPrintPreviewWidget::paintRequested, this,
            [this](QPrinter *p) { m_document->print(p); });

    // --- Кнопки панели ------------------------------------------------
    auto *printButton = new QPushButton(QStringLiteral("🖨 Печать…"), this);
    printButton->setToolTip(QStringLiteral("Выбор принтера и печать документа"));
    auto *htmlButton = new QPushButton(QStringLiteral("📄 Сохранить HTML…"), this);
    htmlButton->setToolTip(QStringLiteral("Экспорт документа в файл HTML (UTF-8)"));
    auto *pdfButton = new QPushButton(QStringLiteral("📕 Сохранить PDF…"), this);
    pdfButton->setToolTip(QStringLiteral("Экспорт документа в файл PDF"));
    auto *closeButton = new QPushButton(QStringLiteral("✖ Закрыть"), this);

    auto *buttons = new QHBoxLayout;
    buttons->addWidget(printButton);
    buttons->addWidget(htmlButton);
    buttons->addWidget(pdfButton);
    buttons->addStretch(1);
    buttons->addWidget(closeButton);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(6, 6, 6, 6);
    root->addWidget(m_preview, 1);

    auto *line = new QFrame(this);
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Sunken);
    root->addWidget(line);
    root->addLayout(buttons);

    connect(closeButton, &QPushButton::clicked, this, &QDialog::reject);
    connect(printButton, &QPushButton::clicked, this,
            &PrintPreviewDialog::doPrint);
    connect(htmlButton, &QPushButton::clicked, this,
            &PrintPreviewDialog::saveHtml);
    connect(pdfButton, &QPushButton::clicked, this,
            &PrintPreviewDialog::savePdf);
}

PrintPreviewDialog::~PrintPreviewDialog()
{
    // Явный порядок удаления: документ -> превью (владельцы-дети диалога) ->
    // принтер (не входит в дерево объектов QWidget).
    delete m_document;
    m_document = nullptr;
    delete m_preview;
    m_preview = nullptr;
    delete m_printer;
    m_printer = nullptr;
}

// ---------------------------------------------------------------------
// Печать на принтер
// ---------------------------------------------------------------------
void PrintPreviewDialog::doPrint()
{
    QPrintDialog dlg(m_printer, this);
    dlg.setWindowTitle(tr("Печать документа"));
    if (dlg.exec() == QDialog::Accepted)
        m_document->print(m_printer);
}

// ---------------------------------------------------------------------
// Экспорт HTML (UTF-8)
// ---------------------------------------------------------------------
void PrintPreviewDialog::saveHtml()
{
    const QString base = QStringLiteral("%1_%2")
                             .arg(safeFileNamePart(windowTitle()))
                             .arg(QDate::currentDate()
                                      .toString(QStringLiteral("yyyy-MM-dd")));
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Сохранить HTML"),
        QStringLiteral("%1.html").arg(base),
        tr("HTML (*.html *.htm);;Все файлы (*)"));
    if (path.isEmpty())
        return;

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QMessageBox::warning(this, tr("Сохранить HTML"),
                             tr("Не удалось создать файл:\n%1")
                                 .arg(file.errorString()));
        return;
    }
    // UTF-8: toUtf8 даёт полную поддержку кириллицы (charset уже
    // объявлен в самом документе).
    file.write(m_html.toUtf8());
    file.close();
}

// ---------------------------------------------------------------------
// Экспорт PDF
// ---------------------------------------------------------------------
void PrintPreviewDialog::savePdf()
{
    const QString base = QStringLiteral("%1_%2")
                             .arg(safeFileNamePart(windowTitle()))
                             .arg(QDate::currentDate()
                                      .toString(QStringLiteral("yyyy-MM-dd")));
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Сохранить PDF"),
        QStringLiteral("%1.pdf").arg(base),
        tr("PDF (*.pdf);;Все файлы (*)"));
    if (path.isEmpty())
        return;

    QPrinter pdfPrinter(QPrinter::HighResolution);
    pdfPrinter.setOutputFormat(QPrinter::PdfFormat);
    pdfPrinter.setOutputFileName(path);
    pdfPrinter.setPageSize(QPageSize(QPageSize::A4));
    pdfPrinter.setPageMargins(printMarginsMm(15), QPageLayout::Millimeter);
    pdfPrinter.setCreator(QCoreApplication::applicationName());
    m_document->print(&pdfPrinter);

    QMessageBox::information(
        this, tr("Экспорт PDF"),
        tr("Документ сохранён в файл: %1").arg(path));
}
