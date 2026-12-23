#ifndef PRINTPREVIEW_H
#define PRINTPREVIEW_H

// Этап 6: диалог печати HTML-документов (аналог MOD_OPENOFFICE legacy-BKO).
//
// QPrintPreviewWidget показывает документ на QPrinter (A4, поля по
// умолчанию для печати 15 мм). Кнопки:
//   Печать… - QPrintDialog + вывод на выбранный принтер;
//   Сохранить HTML… - файл в UTF-8;
//   Сохранить PDF… - QTextDocument::print на QPrinter(PdfFormat).
// Никаких вызовов Word/OpenOffice.

#include "documenttemplates.h"

#include <QDialog>

class QTextDocument;
class QPrintPreviewWidget;
class QPrinter;

class PrintPreviewDialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @param title заголовок окна/документа (в файлах по умолчанию
     *              подставляется в имя; спецсимволы экранируются);
     * @param html  полный HTML-документ (см. DocumentGenerator);
     * @param parent родительский виджет.
     */
    explicit PrintPreviewDialog(const QString &title, const QString &html,
                                QWidget *parent = nullptr);
    ~PrintPreviewDialog() override;

private slots:
    void doPrint();    // печать на принтер (QPrintDialog)
    void saveHtml();   // экспорт HTML в UTF-8
    void savePdf();    // экспорт PDF

private:
    QString m_html;          // исходный HTML (для экспорта как есть)
    QTextDocument *m_document = nullptr;
    QPrintPreviewWidget *m_preview = nullptr;
    QPrinter *m_printer = nullptr;
};

#endif // PRINTPREVIEW_H
