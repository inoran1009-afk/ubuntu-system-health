# Ubuntu System Health

A local GTK3 system status utility with optional Honeygain SDK integration.
System metrics remain available when the SDK is not configured. Bandwidth
sharing is off until the user accepts the in-app disclosure and explicitly
enables it. The SDK library is loaded only after consent (or a previously saved
consent), and the settings screen keeps an always-available stop/opt-out control.

## Build on Ubuntu / Zorin OS (x86_64)

Install build dependencies:

```sh
sudo apt install build-essential pkg-config libgtk-3-dev
```

The app builds without linking the SDK shared library. Install the Honeygain
SDK separately according to its Linux guide, then build the local app:

```sh
make
```

At runtime the app checks `/opt/hgsdk/x64-glibc-2.23/lib` and
`/usr/local/lib` for `libhgsdk.so.1` after consent.

## Configure the SDK API key

The application reads `HGSDK_API_KEY` from its environment, or from
`~/.config/ubuntu-system-health/hgsdk.key`. The key file must be owned by the
current user and have no group/other permissions (mode `600`). Do not commit the
key to source control.

Save a key without echoing it into the terminal:

```sh
chmod +x set-hgsdk-key.sh
./set-hgsdk-key.sh
```

The script prompts twice with hidden input and writes the key with mode `600`.
Alternatively set `HGSDK_API_KEY` in the launching environment.

## Consent behavior

The app never opts a user in automatically. It does not load or initialize the
SDK until the user accepts the disclosure. A clear disclosure and unchecked
confirmation box appear before `hgsdk_opt_in()` is called. Existing consent is
honored on subsequent launches, and the user can stop sharing and revoke
consent at any time.

## Review build

`package-review.sh` creates a Jammy amd64 `.deb` using the key file above. The
key is compiled into that review binary, so it can be recovered from the
artifact. The Honeygain SDK library is not included. The app asks for consent
before asking the user to install the SDK; the reviewer installs the SDK
separately using Honeygain's dashboard download and Linux guide. Obtain approval
for the exact consent text before public release.

Review the current Honeygain Linux integration and legal requirements before
publishing. The consent wording in this prototype is a draft; obtain Honeygain's
approval for the exact text and presentation before production release.
