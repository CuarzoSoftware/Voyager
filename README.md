<img src="data/org.cuarzo.Voyager.svg" width="128" alt="Voyager's logo"/>
<p align="left">
  <a href="https://github.com/CuarzoSoftware/Voyager/blob/main/LICENSE">
    <img src="https://img.shields.io/badge/license-LGPLv2.1-blue.svg" alt="Voyager is released under the LGPLv2.1 license." />
  </a>
  <a href="https://github.com/CuarzoSoftware/Voyager">
    <img src="https://img.shields.io/badge/version-0.1.0-brightgreen" alt="Current Voyager version." />
  </a>
</p>

# Voyager

> This project is part of the [Cuarzo Framework](https://cuarzosoftware.github.io/CuarzoSoftware/). Follow the instructions there to build and install it.

> ⚠️ **This project is a work in progress.**

**Voyager** is the web browser of the Cuarzo desktop, named after the space probes. It's made with
[Kay](https://github.com/CuarzoSoftware/Kay) and [Marco](https://github.com/CuarzoSoftware/Marco), and
[WebKit](https://github.com/CuarzoSoftware/WebKit) draws the pages.

<img src="data/screenshot.png" alt="Voyager showing a web page, with some pinned tabs"/>

### Key Features

* Tabs, pinned tabs and an overview of all of them
* Bookmarks, history and a start page
* One field for addresses and searches, with several search engines
* Drag and drop of pictures, links and text, also with other apps
* Downloads
* When a page can't be opened, it explains what happened and what to do about it
* Notifications of the sites, also while it's closed (see below)
* Video calls, with the camera, the microphone and the screen
* Saves passwords in the system's keyring, and fills them in only when you choose an account and only in the site they belong to

### Push notifications

Sites that you allow can send you notifications while Voyager is closed. A small background task, run by
[Taskd](https://github.com/CuarzoSoftware/Taskd), receives them through Mozilla's push service, the one Firefox uses.

* It only connects while there's a site subscribed.
* The messages are encrypted by the sites: the service sees when they're sent and to which subscription, not what they say.
* Which sites can send them is chosen in Settings, in Notifications.

This project isn't affiliated with Mozilla.

### Building

It's built with the rest of [Cuarzo](https://github.com/CuarzoSoftware/Cuarzo). See its [instructions](https://github.com/CuarzoSoftware/Cuarzo/blob/main/BUILD.md),
as WebKit has to be built first.

### License

GNU LGPL 2.1
