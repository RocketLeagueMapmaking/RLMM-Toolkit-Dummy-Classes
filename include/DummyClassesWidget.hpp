#pragma once

#include <QWidget>

// The content of the plugin's tab.
class DummyClassesWidget : public QWidget {
    Q_OBJECT
public:
    explicit DummyClassesWidget(QWidget* parent = nullptr);

    // Looks for what has changed outside of the plugin. Called every time that the tab is opened
    void refresh();
};
