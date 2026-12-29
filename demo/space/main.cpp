#define GL_GLEXT_PROTOTYPES
#define XR_USE_PLATFORM_XLIB
#define XR_USE_GRAPHICS_API_OPENGL
#include <GL/glx.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>
#include <unistd.h>
#include <time.h>

#define CHECK(call) do { XrResult r = (call); if (XR_FAILED(r)) { \
    fprintf(stderr, "%s failed: %d\n", #call, r); return 1; } } while (0)

#include "flight.hpp"

int main() {
    constexpr int size = 1600;
    const char *ext = XR_KHR_OPENGL_ENABLE_EXTENSION_NAME;
    XrInstanceCreateInfo ci{XR_TYPE_INSTANCE_CREATE_INFO};
    strcpy(ci.applicationInfo.applicationName, "Periapsis");
    ci.applicationInfo.apiVersion = XR_MAKE_VERSION(1,0,0);
    ci.enabledExtensionCount = 1;
    ci.enabledExtensionNames = &ext;
    XrInstance instance;
    CHECK(xrCreateInstance(&ci, &instance));
    XrSystemGetInfo sys{XR_TYPE_SYSTEM_GET_INFO};
    sys.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    XrSystemId id;
    CHECK(xrGetSystem(instance, &sys, &id));
    PFN_xrGetOpenGLGraphicsRequirementsKHR requirements;
    CHECK(xrGetInstanceProcAddr(instance, "xrGetOpenGLGraphicsRequirementsKHR",
                                reinterpret_cast<PFN_xrVoidFunction*>(&requirements)));
    XrGraphicsRequirementsOpenGLKHR req{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_KHR};
    CHECK(requirements(instance, id, &req));

    Display *d = XOpenDisplay(nullptr);
    if (!d) return 1;
    int attrs[] = {GLX_DRAWABLE_TYPE, GLX_PBUFFER_BIT | GLX_WINDOW_BIT, GLX_RENDER_TYPE, GLX_RGBA_BIT, None};
    int n = 0;
    auto configs = glXChooseFBConfig(d, DefaultScreen(d), attrs, &n);
    if (!n) return 1;
    int pb[] = {GLX_PBUFFER_WIDTH, 1, GLX_PBUFFER_HEIGHT, 1, None};
    auto surface = glXCreatePbuffer(d, configs[0], pb);
    auto context = glXCreateNewContext(d, configs[0], GLX_RGBA_TYPE, nullptr, True);
    if (!glXMakeContextCurrent(d, surface, surface, context)) return 1;
    int visual;
    glXGetFBConfigAttrib(d, configs[0], GLX_VISUAL_ID, &visual);
    XrGraphicsBindingOpenGLXlibKHR gl{XR_TYPE_GRAPHICS_BINDING_OPENGL_XLIB_KHR,
        nullptr, d, uint32_t(visual), configs[0], surface, context};
    XrSessionCreateInfo sessionInfo{XR_TYPE_SESSION_CREATE_INFO};
    sessionInfo.next = &gl;
    sessionInfo.systemId = id;
    XrSession session;
    CHECK(xrCreateSession(instance, &sessionInfo, &session));
    XrReferenceSpaceCreateInfo ref{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    ref.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    ref.poseInReferenceSpace.orientation.w = 1;
    XrSpace space;
    CHECK(xrCreateReferenceSpace(session, &ref, &space));

    XrSwapchainCreateInfo sc{XR_TYPE_SWAPCHAIN_CREATE_INFO};
    sc.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
    sc.format = GL_SRGB8_ALPHA8;
    sc.sampleCount = sc.faceCount = sc.arraySize = sc.mipCount = 1;
    sc.width = sc.height = size;
    XrSwapchain chains[2];
    std::vector<XrSwapchainImageOpenGLKHR> textures[2];
    XrCompositionLayerProjectionView eyes[2]{};
    for (int i=0; i<2; ++i) {
        CHECK(xrCreateSwapchain(session, &sc, &chains[i]));
        uint32_t length;
        CHECK(xrEnumerateSwapchainImages(chains[i], 0, &length, nullptr));
        textures[i].resize(length, {XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR});
        CHECK(xrEnumerateSwapchainImages(chains[i], length, &length,
              reinterpret_cast<XrSwapchainImageBaseHeader*>(textures[i].data())));
        eyes[i].type = XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW;
        eyes[i].subImage = {chains[i], {{0,0},{size,size}}, 0};
    }
    Flight flight;
    XrCompositionLayerProjection projection{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    projection.space = space;
    projection.viewCount = 2;
    projection.views = eyes;
    auto layer = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&projection);
    XrTime first = 0;
    int frames = 0;
    bool running = false;
    while (true) {
        XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
        while (xrPollEvent(instance, &event) == XR_SUCCESS) {
            if (event.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) return 0;
            if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
                auto state = reinterpret_cast<XrEventDataSessionStateChanged*>(&event)->state;
                if (state == XR_SESSION_STATE_READY) {
                    XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO};
                    begin.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                    CHECK(xrBeginSession(session, &begin));
                    running = true;
                }
                if (state == XR_SESSION_STATE_FOCUSED) puts("XR_SESSION_STATE_FOCUSED");
                if (state == XR_SESSION_STATE_STOPPING) {
                    CHECK(xrEndSession(session));
                    running = false;
                }
                if (state == XR_SESSION_STATE_EXITING || state == XR_SESSION_STATE_LOSS_PENDING) return 0;
            }
            event = {XR_TYPE_EVENT_DATA_BUFFER};
        }
        if (!running) { usleep(10000); continue; }
        XrFrameState frame{XR_TYPE_FRAME_STATE};
        CHECK(xrWaitFrame(session, nullptr, &frame));
        CHECK(xrBeginFrame(session, nullptr));
        XrViewLocateInfo locate{XR_TYPE_VIEW_LOCATE_INFO};
        locate.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
        locate.displayTime = frame.predictedDisplayTime;
        locate.space = space;
        XrViewState state{XR_TYPE_VIEW_STATE};
        XrView views[2]{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}};
        uint32_t count;
        CHECK(xrLocateViews(session, &locate, &state, 2, &count, views));
        bool draw = frame.shouldRender && count == 2 &&
                    (state.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT);
        if (draw) {
            if (!first) first = locate.displayTime;
            double seconds = (locate.displayTime-first)*1e-9;
            for (int i=0; i<2; ++i) {
                eyes[i].pose = views[i].pose;
                eyes[i].fov = views[i].fov;
                uint32_t index;
                CHECK(xrAcquireSwapchainImage(chains[i], nullptr, &index));
                XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
                wait.timeout = XR_INFINITE_DURATION;
                CHECK(xrWaitSwapchainImage(chains[i], &wait));
                flight.render(textures[i][index].image, size, views[i], seconds);
                CHECK(xrReleaseSwapchainImage(chains[i], nullptr));
            }
            if (++frames % 300 == 1) printf("Stereo frame %d at %.2fs\n", frames, seconds);
        }
        XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};
        end.displayTime = frame.predictedDisplayTime;
        end.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
        end.layerCount = draw ? 1 : 0;
        end.layers = &layer;
        CHECK(xrEndFrame(session, &end));
    }
}
