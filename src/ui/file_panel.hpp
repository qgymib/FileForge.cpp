#pragma once

#include <QWidget>

class QTabWidget;

/**
 * @brief One column of the dual-pane file view.
 *
 * Each panel hosts a multi-tab container. Every tab currently shows a
 * placeholder file-list widget; actual file listing functionality is out
 * of scope for the layout skeleton.
 */
class FilePanel : public QWidget {
    Q_OBJECT

  public:
    /**
     * @brief Construct the panel with a default placeholder tab.
     * @param parent Optional parent widget.
     */
    explicit FilePanel(QWidget *parent = nullptr);

  private:
    /**
     * @brief Add a placeholder file-list tab to the tab widget.
     * @param title Title displayed on the new tab.
     */
    void addPlaceholderTab(const QString &title);

    QTabWidget *tabWidget_;
};
