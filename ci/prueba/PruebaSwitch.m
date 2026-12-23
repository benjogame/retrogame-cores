// App mínima para probar el motor de Switch en el simulador: abre un .nro y escribe los FPS cada segundo.
#import <UIKit/UIKit.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include <dlfcn.h>

static void *sim(void *h, const char *n) {
    void *p = dlsym(h, n);
    if (!p) { printf("PRUEBA falta el símbolo %s\n", n); fflush(stdout); exit(3); }
    return p;
}
static void *abrir(NSString *rel) {
    NSString *p = [NSBundle.mainBundle.privateFrameworksPath stringByAppendingPathComponent:rel];
    void *h = dlopen(p.UTF8String, RTLD_NOW | RTLD_GLOBAL);
    if (!h) { printf("PRUEBA dlopen falló: %s\n", dlerror()); fflush(stdout); exit(2); }
    return h;
}
static void evento(const char *n, const void *d, size_t len) {
    printf("PRUEBA evento %s %.*s\n", n, (int)len, d ? (const char *)d : ""); fflush(stdout);
}

@interface Vista : UIView @end
@implementation Vista
+ (Class)layerClass { return CAMetalLayer.class; }
@end

@interface AppDelegate : UIResponder <UIApplicationDelegate>
@property (strong) UIWindow *window;
@end
@implementation AppDelegate
- (BOOL)application:(UIApplication *)a didFinishLaunchingWithOptions:(NSDictionary *)o {
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    UIViewController *vc = [UIViewController new];
    vc.view = [[UIView alloc] initWithFrame:self.window.bounds];
    vc.view.backgroundColor = UIColor.darkGrayColor;
    Vista *v = [[Vista alloc] initWithFrame:CGRectMake(0, 0, 640, 360)];
    v.contentScaleFactor = 2;
    [vc.view addSubview:v];
    self.window.rootViewController = vc;
    [self.window makeKeyAndVisible];
    CAMetalLayer *capa = (CAMetalLayer *)v.layer;
    capa.device = MTLCreateSystemDefaultDevice();
    capa.drawableSize = CGSizeMake(1280, 720);
    printf("PRUEBA GPU: %s\n", capa.device.name.UTF8String);

    setenv("HAS_TXM", "0", 1);
    setenv("DUAL_MAPPED_JIT", "1", 1);
    setenv("MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS", capa.device.argumentBuffersSupport >= MTLArgumentBuffersTier2 ? "1" : "0", 0); // se puede cambiar desde fuera
    abrir(@"libMoltenVK.dylib");
    abrir(@"BreakpointJIT.framework/BreakpointJIT");
    void *ayuda = abrir(@"RyujinxHelper.framework/RyujinxHelper");
    ((void (*)(void (*)(const char *, const void *, size_t)))sim(ayuda, "retro_switch_set_callbacks"))(evento);
    void *sdl = abrir(@"SDL2.framework/SDL2");
    ((void (*)(void))sim(sdl, "SDL_SetMainReady"))();
    ((void (*)(int))sim(sdl, "SDL_iPhoneSetEventPump"))(1);
    printf("PRUEBA SDL_Init=%d\n", ((int (*)(uint32_t))sim(sdl, "SDL_Init"))(0x4000 | 0x10));
    void *m = abrir(@"SwitchCore.framework/SwitchCore");
    ((void (*)(void))sim(m, "initialize"))();
    printf("PRUEBA initialize hecho\n"); fflush(stdout);
    printf("PRUEBA JIT=%d\n", ((bool (*)(void))sim(m, "initialize-dualmapped"))()); fflush(stdout);
    ((void (*)(void *))sim(m, "set_native_window"))((__bridge void *)capa);
    ((void (*)(int, int))sim(m, "set_view_size"))(1280, 720);
    int (*fps)(void) = sim(m, "get_current_fps");
    int (*principal)(int, char **) = sim(m, "main_ryujinx_sdl");
    NSString *rom = NSProcessInfo.processInfo.environment[@"ROM"];
    NSThread *t = [[NSThread alloc] initWithBlock:^{
        const char *args[] = { rom.UTF8String, "--graphics-backend", "Vulkan", "--memory-manager-mode", "HostMappedUnsafe",
            "--exclusive-fullscreen", "true", "--exclusive-fullscreen-width", "1280", "--exclusive-fullscreen-height", "720",
            "--input-id-1", "0", "--ignore-missing-services" };
        int r = principal(sizeof args / sizeof *args, (char **)args);
        printf("PRUEBA el motor terminó: %d\n", r); fflush(stdout);
    }];
    t.stackSize = 16 << 20;
    t.qualityOfService = NSQualityOfServiceUserInteractive;
    [t start];
    __block int s = 0;
    [NSTimer scheduledTimerWithTimeInterval:1 repeats:YES block:^(NSTimer *x) {
        printf("PRUEBA t=%d FPS=%d\n", ++s, fps()); fflush(stdout);
    }];
    return YES;
}
@end

int main(int c, char **v) { @autoreleasepool { return UIApplicationMain(c, v, nil, @"AppDelegate"); } }
