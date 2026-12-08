Ubuntu System Health — Honeygain SDK review candidate 0.1.0

Target: Ubuntu 22.04 / Zorin OS 17, x86_64.

This package contains the application, but intentionally does not redistribute
the Honeygain SDK shared library. Install the app first and launch it. The user
must accept the in-app disclosure before installing the SDK on that device.
After consent is saved, install the SDK from the Honeygain Developers Dashboard
using Honeygain's Linux instructions, then reopen the app. The application looks
for libhgsdk.so.1 in /usr/local/lib and /opt/hgsdk/x64-glibc-2.23/lib.

The review candidate binary has the app-specific SDK API key compiled into it
so the reviewer can initialize the SDK. The key is recoverable from the binary.
Do not publish this artifact publicly unless you accept that exposure or have
confirmed with Honeygain that this is the intended key distribution model.
The public source archive contains no key.

Review flow:
1. Install this .deb and launch Ubuntu System Health from the desktop menu.
2. Open “閱讀說明並選擇啟用”, review the draft disclosure, tick its unchecked
   confirmation box, and click “同意並啟用”.
3. After consent is saved, install the SDK separately using Honeygain's Linux
   guide, then reopen this app to initialize and start the SDK.
4. Use “停止並撤回同意” to stop the SDK and revoke consent at any time.

The consent wording is a draft and must be approved by Honeygain before public
release. System metrics are read locally and are not uploaded by this utility.
