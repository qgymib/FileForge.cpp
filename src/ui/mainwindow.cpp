#include "ui/mainwindow.hpp"

#include <QAction>
#include <QLabel>
#include <QMenuBar>
#include <QSplitter>
#include <QStatusBar>
#include <QToolBar>
#include <QTreeView>

#include "ui/file_panel.hpp"

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent), directoryTree_(nullptr) {
    setWindowTitle(QStringLiteral("FileForge"));
    resize(1280, 800);

    buildMenuBar();
    buildToolBar();
    buildCentralArea();
    buildStatusBar();
}

void MainWindow::buildMenuBar() {
    QMenu *fileMenu = menuBar()->addMenu(QStringLiteral("&File"));
    fileMenu->addAction(QStringLiteral("&Open"));
    fileMenu->addAction(QStringLiteral("E&xit"));
    menuBar()->addMenu(QStringLiteral("&Edit"));
    menuBar()->addMenu(QStringLiteral("&View"));
    menuBar()->addMenu(QStringLiteral("&Tools"));
    menuBar()->addMenu(QStringLiteral("&Help"));
}

void MainWindow::buildToolBar() {
    QToolBar *toolBar = addToolBar(QStringLiteral("Main"));
    toolBar->setMovable(false);
    toolBar->addAction(QStringLiteral("Back"));
    toolBar->addAction(QStringLiteral("Forward"));
    toolBar->addAction(QStringLiteral("Up"));
    toolBar->addSeparator();
    toolBar->addAction(QStringLiteral("Copy"));
    toolBar->addAction(QStringLiteral("Move"));
    toolBar->addAction(QStringLiteral("Delete"));
}

void MainWindow::buildCentralArea() {
    auto *centralSplitter = new QSplitter(Qt::Horizontal, this);

    directoryTree_ = new QTreeView(centralSplitter);
    directoryTree_->setHeaderHidden(false);

    auto *panelSplitter = new QSplitter(Qt::Horizontal, centralSplitter);
    panelSplitter->addWidget(new FilePanel(panelSplitter));
    panelSplitter->addWidget(new FilePanel(panelSplitter));
    panelSplitter->setStretchFactor(0, 1);
    panelSplitter->setStretchFactor(1, 1);

    centralSplitter->addWidget(directoryTree_);
    centralSplitter->addWidget(panelSplitter);
    centralSplitter->setStretchFactor(0, 1);
    centralSplitter->setStretchFactor(1, 8);

    setCentralWidget(centralSplitter);
}

void MainWindow::buildStatusBar() {
    statusBar()->showMessage(QStringLiteral("Ready"));
    auto *itemCountLabel = new QLabel(QStringLiteral("0 items selected"), this);
    statusBar()->addPermanentWidget(itemCountLabel);
}
