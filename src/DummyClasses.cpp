#include "DummyClasses.hpp"

#include "DummyClassesWidget.hpp"
#include "PluginManifest.hpp"

DummyClasses::DummyClasses() = default;
DummyClasses::~DummyClasses() = default;

// Edit PluginManifest.hpp instead of this
QVariantMap DummyClasses::manifest() const {
    return {
        { "id", PluginManifest::ID },
        { "title", PluginManifest::TITLE },
        { "author", PluginManifest::AUTHOR },
        { "version", PluginManifest::VERSION },
        { "description", PluginManifest::DESCRIPTION },
        { "website", PluginManifest::WEBSITE },
        { "toolkitVersionMin", PluginManifest::TOOLKIT_VERSION_MIN },
        { "icon", PluginManifest::ICON },
    };
}

QWidget* DummyClasses::start() {
    mWidget = std::make_unique<DummyClassesWidget>();
    return mWidget.get();
}

void DummyClasses::tabOpened() {
    mWidget->refresh();
}

void DummyClasses::stop() {
    mWidget.reset();
}
