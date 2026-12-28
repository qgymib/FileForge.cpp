#include "ui/file_panel.hpp"

#include <QTabWidget>
#include <QVBoxLayout>

FilePanel::FilePanel(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    tabWidget_ = new QTabWidget(this);
    tabWidget_->setTabsClosable(false);
    layout->addWidget(tabWidget_);

    addPlaceholderTab(QStringLiteral("C:\\"));
}

void FilePanel::addPlaceholderTab(const QString &title) {
    auto *placeholder = new QWidget(tabWidget_);
    tabWidget_->addTab(placeholder, title);
}
