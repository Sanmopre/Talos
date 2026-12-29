# Install and start

There is nothing to install, really. You download one file, unpack it and start the program. sen, JSBSim, the window and the voices are all inside.

## Download

Take the file for your computer from the [releases](https://github.com/Sanmopre/sen-jsbsim/releases). Each is between 400 and 500 MB, mostly because it can hear and speak without the internet.

**On Windows**

1. Extract `talos-<version>-windows-x64.zip` into a folder of its own.
2. Double-click `TALOS.exe`.
3. Windows may warn you about an unknown publisher, because the program is not signed. Choose *More info*, then *Run anyway*.

**On Linux**

1. Extract `talos-<version>-linux-x64.tar.gz`.
2. Double-click `talos`, or run `./talos` in a terminal.

You need a desktop such as GNOME or KDE, and a system that is not older than Ubuntu 22.04 (glibc 2.35).

## What you should see

A window opens, the camera falls from space, and five aircraft are already in the air over the Alps. You did nothing yet, and they are flying: that is the idea.

![The page with one F-16 selected](images/overview.jpg "Five aircraft over the Alps near Innsbruck, with viper1 chosen.")

++f11++ fills the screen and ++f5++ loads the page again. When you close the window, everything stops with it.

Now take the tour: [your first ten minutes](first-flight.md).

## Good to have

Nothing here is needed to begin. Come back when you miss it.

**A graphics card.** Without one the program still works, but it draws more simply and leaves out the effects that move by themselves.

**A microphone.** You can also write everything that you could say.

**Relief without the internet.** The mountains come from the internet by default. If you download [one file](map.md#heights-without-internet), Spain and Portugal are there without it.

**A language model.** Short orders and Talos work without any. For long orders in your own words, or in other languages, connect [Claude or a model on your own computer](commander.md).

**Iris.** If you want to see the aircraft in a real landscape, [connect Iris](iris.md).

## In your browser instead

If you prefer the browser that you know, start `tools/browser.bat` on Windows or `tools/browser.sh` on Linux. The page is then at <http://localhost:8080/talos/>.

Only your own computer can open it. To let others in, set `address: 0.0.0.0` in [config/talos.yaml](../config/talos.yaml). Think about who is on your network first, because there is no password.

## Coming from an older version

Before 0.1.0 the program was called Fleet. If you had one of those:

- The configuration is now `config/talos.yaml`. Copy your changes into it.
- The page moved to `/talos/`, and its settings start afresh.
- Your old recordings still play. Their aircraft appear as those of another program.
- Your own sen programs need the new names: `talos` instead of `fleet`.
- A file with heights works in the new version too. Move it into the new `heights` folder.
