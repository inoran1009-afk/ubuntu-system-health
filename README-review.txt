Ubuntu System Health — Honeygain SDK review candidate 0.2.0

Target: Ubuntu 22.04 / Zorin OS 17, x86_64.

This package does not contain the Honeygain SDK or an API key. Configure the
SDK API key separately through HGSDK_API_KEY or the per-user key file described
in the project documentation. Install the SDK from the Honeygain Developers
Dashboard and follow Honeygain's current Linux integration guide.

Consent and opt-in:
1. Launch Ubuntu System Health from the desktop menu.
2. Select “閱讀說明並選擇啟用”, read the bandwidth and IP-use disclosure,
   check the unchecked consent box, and select “同意並啟用”.
3. The application then loads and starts the Honeygain SDK if it is installed
   and configured. Consent is never assumed from the API key alone.
4. Select “停止並撤回同意” at any time to stop the SDK, revoke consent, and
   clear the locally stored health-history samples.

Reward feature:
After explicit consent, the app records CPU, memory, disk, uptime, and active
network-interface counts locally once per minute while the app is running. It
shows a rolling 24-hour CPU and memory summary and enables CSV export. The
history is not uploaded by this utility. Samples are stored under the user's
XDG data directory with user-only permissions. Withdrawing consent clears the
history file. Basic live health checks remain available without SDK consent.

The historical trend starts collecting after consent; it does not include
measurements from before opt-in. Keep the application open to gather samples.
Honeygain must approve the final consent wording and integration before a
production release. This candidate has not been validated in a clean Ubuntu
22.04 virtual machine.
