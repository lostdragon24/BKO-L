#ifndef CONTAINERSELECTORDIALOG_H
#define CONTAINERSELECTORDIALOG_H

#include <QDialog>
#include <QTreeView>
#include <QStandardItemModel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QString>

QT_BEGIN_NAMESPACE
class QStandardItem;
QT_END_NAMESPACE

class ContainerSelectorDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ContainerSelectorDialog(QWidget *parent = nullptr);
    ~ContainerSelectorDialog();

    QString selectedContainerId() const { return m_selectedId; }
    QString selectedContainerName() const { return m_selectedName; }

private slots:
    void onTreeClicked(const QModelIndex &index);
    void onSelect();
    void onCancel();
    void onCreateNew();

private:
    void loadContainers();
    void addContainerToModel(const QString &id, const QString &name, 
                            const QString &type, const QString &parentId,
                            QStandardItem *parentItem);
    QStandardItem *findItemById(const QString &id) const;

private:
    QTreeView *m_treeView;
    QStandardItemModel *m_model;
    QPushButton *m_selectButton;
    QPushButton *m_cancelButton;
    QString m_selectedId;
    QString m_selectedName;
    QPushButton *m_createButton;
};

#endif // CONTAINERSELECTORDIALOG_H
