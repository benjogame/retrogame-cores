// App mínima para probar el motor de PS3 en el simulador: instala la carpeta JUEGO, la arranca y escribe los FPS cada segundo.
#import <UIKit/UIKit.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include "RPCS3IOS.h"

#define DI(...) do { printf("PRUEBA " __VA_ARGS__); printf("\n"); fflush(stdout); } while (0)

static void registro(void *u, int32_t nivel, const char *m) { printf("[%d] %s\n", nivel, m); fflush(stdout); }
static void principal(void *u, rpcs3_ios_main_thread_task tarea, void *ctx) {
    dispatch_async(dispatch_get_main_queue(), ^{ tarea(ctx); });
}
static void encontrado(void *u, const rpcs3_ios_game_info *g) {
    DI("juego %s «%s» arrancable=%u", g->title_id, g->title, g->bootable);
    if (g->bootable) *(__strong NSString **)u = @(g->title_id);
}

@interface Vista : UIView @end
@implementation Vista
+ (Class)layerClass { return CAMetalLayer.class; }
@end

@interface AppDelegate : UIResponder <UIApplicationDelegate>
@property (strong) UIWindow *window;
@end
@implementation AppDelegate
- (void)arrancar:(CAMetalLayer *)capa {
    NSFileManager *fm = NSFileManager.defaultManager;
    // El motor crea antes una carpeta «rpcs3»; en el simulador «RPCS3» choca con ella.
    NSString *datos = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support/PS3"];
    NSString *cache = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Caches/PS3"];
    for (NSString *d in @[datos, cache]) [fm createDirectoryAtPath:d withIntermediateDirectories:YES attributes:nil error:nil];
    rpcs3_ios_config c = { .abi_version = RPCS3_IOS_ABI_VERSION, .struct_size = sizeof c,
        .application_support_path = datos.UTF8String, .cache_path = cache.UTF8String,
        .log_callback = registro, .main_thread_callback = principal };
    rpcs3_ios_status r = rpcs3_ios_initialize(&c);
    DI("initialize=%d %s (%s)", r, rpcs3_ios_last_error(), rpcs3_ios_build_info());
    if (r) return;
    uint64_t salida = 0;
    r = rpcs3_ios_run_llvm_self_test(41, &salida);
    DI("JIT LLVM=%d resultado=%llu", r, salida);
    NSError *e = nil;
    NSString *juegos = [datos stringByAppendingPathComponent:@"games/ExtractedGames"];
    BOOL creada = [fm createDirectoryAtPath:juegos withIntermediateDirectories:YES attributes:nil error:&e];
    DI("carpeta de juegos creada=%d %s", creada, e.description.UTF8String ?: "");
    r = rpcs3_ios_install_folder(NSProcessInfo.processInfo.environment[@"JUEGO"].UTF8String, NULL, NULL);
    DI("install_folder=%d %s", r, r ? rpcs3_ios_last_error() : "");
    __strong NSString *titulo = nil;
    rpcs3_ios_enumerate_games(encontrado, &titulo);
    rpcs3_ios_display_surface s = { sizeof s, 1280, 720, 60, (__bridge void *)capa };
    r = rpcs3_ios_set_display_surface(&s);
    DI("superficie=%d", r);
    if (!titulo) return;
    r = rpcs3_ios_boot_game(titulo.UTF8String, NULL);
    DI("boot=%d %s", r, r ? rpcs3_ios_last_error() : "");
}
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
    DI("GPU: %s", capa.device.name.UTF8String);
    NSThread *t = [[NSThread alloc] initWithBlock:^{ [self arrancar:capa]; }];
    t.stackSize = 8 << 20;
    [t start];
    __block int n = 0;
    [NSTimer scheduledTimerWithTimeInterval:1 repeats:YES block:^(NSTimer *x) {
        rpcs3_ios_performance_metrics m = { .struct_size = sizeof m };
        rpcs3_ios_get_performance_metrics(&m);
        char etapa[128] = ""; uint32_t hecho = 0, total = 0;
        rpcs3_ios_get_boot_progress(&hecho, &total, etapa, sizeof etapa);
        DI("t=%d estado=%d FPS=%.1f CPU=%.0f%% GPU=%.0f%% RAM=%llu MB válidos=%x etapa=%s %u/%u", ++n, rpcs3_ios_get_emulation_state(),
           m.frames_per_second, m.cpu_usage_percent, m.gpu_usage_percent, m.memory_used_bytes >> 20, m.valid_fields, etapa, hecho, total);
    }];
    return YES;
}
@end

int main(int c, char **v) { @autoreleasepool { return UIApplicationMain(c, v, nil, @"AppDelegate"); } }
