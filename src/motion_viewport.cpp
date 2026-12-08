#include "motion_viewport.h"

#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>

#include <windows.h>
#include <wrl.h>
#include <WebView2.h>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

struct MotionViewport::Browser {
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> view;
    bool comInitialized = false;
};

MotionViewport::MotionViewport(const QString& root, QWidget* parent)
    : QWidget(parent), browser(std::make_unique<Browser>()), folder(root)
{
    setAttribute(Qt::WA_NativeWindow);
    setMinimumSize(300, 180);
}

MotionViewport::~MotionViewport()
{
    if (browser->controller) browser->controller->Close();
    browser->view.Reset();
    browser->controller.Reset();
    if (browser->comInitialized) CoUninitialize();
}

bool MotionViewport::extractViewer()
{
    QDir files(folder);
    const QStringList names{
        "index.html", "viewer.css", "viewer.js",
        "vendor/build/three.module.min.js", "vendor/build/three.core.min.js",
        "vendor/examples/jsm/controls/OrbitControls.js", "vendor/examples/jsm/loaders/GLTFLoader.js",
        "vendor/examples/jsm/utils/BufferGeometryUtils.js"};
    for (const auto& name : names) {
        const auto destination = files.filePath("viewer/" + name);
        if (QFileInfo::exists(destination)) continue;
        if (!files.mkpath(QFileInfo(destination).path())
            || !QFile::copy(":/motion-viewer/" + name, destination)) return false;
    }
    return true;
}

void MotionViewport::loadScene(const QString& relativePath)
{
    ready = false;
    if (relativePath.isEmpty()) {
        location.clear();
        return;
    }
    static const QRegularExpression valid("^[0-9a-f-]+/[0-9a-f-]+/Scene\\.glb$");
    if (!valid.match(relativePath).hasMatch()) {
        emit unavailable("The animated scene path is invalid.");
        return;
    }
    location = "https://cai-motion.local/viewer/index.html?scene=/" + relativePath;
    if (browser->view) {
        navigate();
    } else if (!browser->comInitialized && (!extractViewer() || !initialize())) {
        emit unavailable("The embedded 3D preview requires the Microsoft Edge WebView2 runtime.");
    }
}

bool MotionViewport::initialize()
{
    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(initialized)) return false;
    browser->comInitialized = true;
    const auto profile = QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
        .filePath("MotionStudio/WebView");
    if (!QDir().mkpath(profile)) return false;
    const auto userFolder = QDir::toNativeSeparators(profile).toStdWString();
    const QPointer<MotionViewport> viewer(this);
    const auto result = CreateCoreWebView2EnvironmentWithOptions(nullptr, userFolder.c_str(), nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [viewer](HRESULT error, ICoreWebView2Environment* environment) -> HRESULT {
                if (!viewer) return S_OK;
                if (FAILED(error) || !environment) {
                    emit viewer->unavailable("WebView2 could not start. Open the scene in Blender.");
                    return S_OK;
                }
                const auto start = environment->CreateCoreWebView2Controller(reinterpret_cast<HWND>(viewer->winId()),
                    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [viewer](HRESULT status, ICoreWebView2Controller* controller) -> HRESULT {
                            if (!viewer) return S_OK;
                            if (FAILED(status) || !controller) {
                                emit viewer->unavailable("WebView2 could not create the 3D viewport.");
                                return S_OK;
                            }
                            auto& host = *viewer->browser;
                            host.controller = controller;
                            if (FAILED(controller->get_CoreWebView2(&host.view))) {
                                emit viewer->unavailable("WebView2 viewport initialization failed.");
                                return S_OK;
                            }
                            ComPtr<ICoreWebView2_3> mapping;
                            const auto path = QDir::toNativeSeparators(viewer->folder).toStdWString();
                            if (FAILED(host.view.As(&mapping))
                                || FAILED(mapping->SetVirtualHostNameToFolderMapping(L"cai-motion.local",
                                    path.c_str(), COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_DENY))) {
                                emit viewer->unavailable("The generated scene could not be opened in the viewport.");
                                return S_OK;
                            }
                            ComPtr<ICoreWebView2Settings> settings;
                            if (SUCCEEDED(host.view->get_Settings(&settings))) {
                                settings->put_AreDevToolsEnabled(FALSE);
                                settings->put_AreDefaultContextMenusEnabled(FALSE);
                                settings->put_AreDefaultScriptDialogsEnabled(FALSE);
                                settings->put_IsStatusBarEnabled(FALSE);
                            }
                            EventRegistrationToken token;
                            host.view->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
                                [viewer](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
                                    LPWSTR uri = nullptr;
                                    args->get_Uri(&uri);
                                    if (!viewer || viewer->location != QString::fromWCharArray(uri ? uri : L""))
                                        args->put_Cancel(TRUE);
                                    CoTaskMemFree(uri);
                                    return S_OK;
                                }).Get(), &token);
                            host.view->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
                                [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
                                    args->put_Handled(TRUE);
                                    return S_OK;
                                }).Get(), &token);
                            host.view->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                                [viewer](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                                    if (!viewer) return S_OK;
                                    LPWSTR source = nullptr;
                                    args->get_Source(&source);
                                    const auto origin = QString::fromWCharArray(source ? source : L"");
                                    CoTaskMemFree(source);
                                    if (origin != viewer->location) return S_OK;
                                    LPWSTR value = nullptr;
                                    args->TryGetWebMessageAsString(&value);
                                    const auto message = QString::fromWCharArray(value ? value : L"");
                                    CoTaskMemFree(value);
                                    if (message == "ready") {
                                        viewer->ready = true;
                                        viewer->setClock(viewer->clockMs, viewer->running);
                                        emit viewer->available();
                                    } else if (message.startsWith("error:")) {
                                        emit viewer->unavailable(message.mid(6).left(180));
                                    }
                                    return S_OK;
                                }).Get(), &token);
                            viewer->resizeBrowser();
                            viewer->navigate();
                            return S_OK;
                        }).Get());
                if (FAILED(start)) emit viewer->unavailable("Could not open the WebView2 controller.");
                return S_OK;
            }).Get());
    return SUCCEEDED(result);
}

void MotionViewport::navigate()
{
    if (!browser->view || location.isEmpty()) return;
    const auto url = location.toStdWString();
    if (FAILED(browser->view->Navigate(url.c_str()))) {
        emit unavailable("Could not open the local 3D viewport.");
        return;
    }
    QTimer::singleShot(15000, this, [this, expected = location] {
        if (!ready && location == expected) emit unavailable("The interactive 3D viewport did not finish loading.");
    });
}

void MotionViewport::setClock(qint64 ms, bool playing)
{
    clockMs = ms;
    running = playing;
    if (!ready || !browser->view) return;
    const auto payload = QString("{\"ms\":%1,\"playing\":%2}").arg(ms).arg(playing ? "true" : "false").toStdWString();
    browser->view->PostWebMessageAsJson(payload.c_str());
}

void MotionViewport::resizeBrowser()
{
    if (!browser || !browser->controller) return;
    RECT bounds{};
    GetClientRect(reinterpret_cast<HWND>(winId()), &bounds);
    browser->controller->put_Bounds(bounds);
    browser->controller->put_IsVisible(isVisible());
}

bool MotionViewport::event(QEvent* value)
{
    const auto result = QWidget::event(value);
    if (value->type() == QEvent::Resize || value->type() == QEvent::Show || value->type() == QEvent::Hide)
        resizeBrowser();
    return result;
}
