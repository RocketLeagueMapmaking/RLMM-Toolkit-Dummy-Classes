#pragma once

#include <QObject>
#include <QVariantMap>

#include <memory>

#include "RLMMInterface.hpp"

class ClassTasks;
class DummyClassesWidget;

// What RLMM Toolkit loads. RLMMInterface.hpp explains when it calls what.
class DummyClasses : public QObject, public RLMMInterface {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID RLMMInterface_iid)
    Q_INTERFACES(RLMMInterface)

public:
    DummyClasses();
    ~DummyClasses();

    QVariantMap manifest() const override;
    QWidget* start() override;
    void tabOpened() override;
    void stop() override;

private:
    // These only exist between start() and stop(). The widget uses the tasks.
    std::unique_ptr<ClassTasks> mTasks;
    std::unique_ptr<DummyClassesWidget> mWidget;
};
