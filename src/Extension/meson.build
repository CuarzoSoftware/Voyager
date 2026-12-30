# Loaded by WebKit in the process of each page. In a folder of its own: WebKit loads everything that's there
shared_module(
    'cz-voyager-extension',
    sources : ['Extension.cpp'],
    include_directories : ['..'],
    dependencies : [webkit_dep], # wpe-web-process-extension-2.0 is the same library and headers
    gnu_symbol_visibility : 'hidden',
    build_rpath : webkit_rpath,
    install_rpath : webkit_rpath,
    name_prefix : '',
    install : true,
    install_dir : extensions_dir)
