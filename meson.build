project(
    'cz-voyager',
    'cpp',
    version : '0.1.0',
    meson_version: '>= 0.60.0',
    default_options: [
        'warning_level=2',
        'cpp_std=c++20',
        'buildtype=release',
    ]
)

cz_core_dep    = dependency('cz-core', fallback : ['cz-core', 'cz_core_dep'])
cz_skia_dep    = dependency('cz-skia', fallback : ['cz-skia', 'cz_skia_dep'], include_type : 'system')
cz_ream_dep    = dependency('cz-ream', fallback : ['cz-ream', 'cz_ream_dep'])
cz_kay_dep     = dependency('cz-kay', fallback : ['cz-kay', 'cz_kay_dep'])
cz_webview_dep = dependency('cz-kay-webview', fallback : ['cz-kay', 'cz_kay_webview_dep'])
cz_marco_dep   = dependency('cz-marco', fallback : ['cz-marco', 'cz_marco_dep'])
cz_services_dep = dependency('cz-services', fallback : ['cz-services', 'cz_services_dep'])
cz_heaven_dep  = dependency('cz-heaven-client', fallback : ['cz-heaven', 'cz_heaven_client_dep'])

cz_taskd_dep   = dependency('cz-taskd', fallback : ['cz-taskd', 'cz_taskd_dep'])
systemd_dep    = dependency(['libsystemd', 'libelogind', 'basu'])
curl_dep       = dependency('libcurl')                      # The connection to the push service
crypto_dep     = dependency('libcrypto', version : '>= 3')  # Its messages are encrypted

# WebKit's WPE port, built by cz-webkit (see README.md)
webkit_dep     = dependency('wpe-webkit-2.0', version : '>= 2.54', include_type : 'system')
webkit_libdir  = webkit_dep.get_variable(pkgconfig : 'libdir', internal : 'libdir')
webkit_rpath   = webkit_libdir.startswith('/usr/lib') and not webkit_libdir.contains('cz-webkit') ? '' : webkit_libdir

# What Voyager runs in the process of each page
extensions_dir = get_option('prefix') / get_option('libdir') / 'cz-voyager'
subdir('src/Extension')

executable(
    'cz-voyager',
    cpp_args : ['-DAPP_VERSION="' + meson.project_version() + '"', '-DEXTENSIONS_PATH="' + extensions_dir + '"'],
    sources : run_command('find', './src/App', '-type', 'f', '-name', '*.cpp', check : true).stdout().strip().split('\n'),
    include_directories : ['./src'],
    dependencies : [cz_core_dep, cz_skia_dep, cz_ream_dep, cz_kay_dep, cz_webview_dep, cz_marco_dep, cz_services_dep, cz_heaven_dep, webkit_dep],
    build_rpath : webkit_rpath,
    install_rpath : webkit_rpath,
    install : true)

install_data('data/org.cuarzo.Voyager.desktop',
    install_dir : get_option('datadir') / 'applications')

# The app's logo
install_data('data/org.cuarzo.Voyager.svg',
    install_dir : get_option('datadir') / 'icons/hicolor/scalable/apps')

# -------------- TASK --------------

# The messages that sites push, even while the browser isn't running: loaded by cz-taskd from its tasks directory
tasks_dir = cz_taskd_dep.get_variable(pkgconfig : 'tasksdir', internal : 'tasksdir')

shared_module(
    'cz-voyager-task',
    sources : run_command('find', './src/Task', '-type', 'f', '-name', '*.cpp', check : true).stdout().strip().split('\n'),
    include_directories : ['./src'],
    cpp_args : [
        '-DVOYAGER_PATH="' + get_option('prefix') / get_option('bindir') / 'cz-voyager"',
        meson.get_compiler('cpp').get_supported_arguments('-fno-gnu-unique')], # So cz-taskd can unload it (and load it again updated)
    dependencies : [cz_core_dep, cz_taskd_dep, systemd_dep, curl_dep, crypto_dep],
    name_prefix : '',
    install : true,
    install_dir : tasks_dir)

# -------------- TESTS --------------

test('push', executable('cz-voyager-push-tests', 'tests/push-tests.cpp', 'src/Task/Crypto.cpp', 'src/Task/Json.cpp',
    include_directories : ['./src'], dependencies : [cz_core_dep, crypto_dep], install : false))
