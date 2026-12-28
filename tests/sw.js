self.addEventListener("install",()=>self.skipWaiting());self.addEventListener("activate",e=>e.waitUntil(clients.claim()));
self.addEventListener("notificationclick",e=>{e.waitUntil((async()=>{for(const c of await clients.matchAll({includeUncontrolled:true}))c.postMessage("clicked "+e.notification.title);e.notification.close();await clients.openWindow(e.notification.data.u)})())});
self.addEventListener("notificationclose",e=>{e.waitUntil((async()=>{for(const c of await clients.matchAll({includeUncontrolled:true}))c.postMessage("closed")})())});
