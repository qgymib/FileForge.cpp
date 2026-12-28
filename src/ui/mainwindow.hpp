#pragma once

#include <QMainWindow>

class QTreeView;

/**
 * @brief Top-level application window.
 *
 * Assembles the classic file-manager layout skeleton: menu bar, tool bar,
 * a directory tree on the left, a dual-pane multi-tab file view on the
 * right, and a status bar at the bottom. All widgets are placeholders.
 */
class MainWindow : public QMainWindow {
    Q_OBJECT

  public:
    explicit MainWindow(QWidget *parent = nullptr);

  private:
    /**
     * @brief Create the placeholder menu bar and tool bar.
     */
    void buildMenuBar();
    void buildToolBar();

    /**
     * @brief Build the central widget: tree on the left, dual panels on the right.
     */
    void buildCentralArea();

    /**
     * @brief Show the placeholder status bar content.
     */
    void buildStatusBar();

    QTreeView *directoryTree_;
};
