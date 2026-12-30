# The pilots, by radio

The quickest way to command an aircraft is to say so. Hold **Hold to talk** at the bottom left, or the key ++t++, speak, and let go. The pilot does it and answers aloud, each with a voice of its own.

![Three orders by radio at the bottom left, with the answers of the pilots](images/radio.jpg "Three orders and their answers, at the bottom left.")

You can also write the order. Whoever you call by radio later reports what became of it, such as a figure that is finished.

## How to say it

Say **who**, then **what**. If you leave out who, it goes to those who are chosen.

> Viper one, turn north, climb to 20,000 feet, speed 400 knots.

| Say | For example |
|---|---|
| Who | "Viper one", "Vipers", "Blue team", "Viper one and Herky", "Everybody" |
| Where to | "turn left heading two seven zero", "turn right 30 degrees", "break left", "go north", "orbit" |
| Height, speed | "climb to 25,000 feet", "descend to flight level one five zero", "climb to angels 20", "speed 350 knots" |
| Runways | "cleared for take-off", "take off and climb to 5,000 feet", "land", "land at Seville, runway two seven", "touch and go at lima echo zulu lima" |
| Figures | "do a barrel roll to the left", "Immelmann", "fly a zoom climb" |
| With others | "join on Viper two", "follow Herky", "high yo-yo on Toro one", "attack the red team", "shake off Toro one", "fox two on Toro one" |
| [Radar and jammer](sensors.md) | "radar on", "lock red1", "break lock", "jammer on" |
| For show | "drop six flares", "smoke on", "guns" |
| Questions | "status", "say fuel", "what's your position", "radio check" |

You will sometimes hear a no, always with the reason: "Herky, unable, this aircraft is not built for aerobatics". When you call several at once, the first one answers for all who can.

## Who understands you

Short orders in English are understood by the page itself, at once, without any language model.

Whatever it does not understand to the last word goes to the [commander](commander.md), if there is one. That one also takes several steps, places by name and other languages: "blue team, climb to 25,000 ft and circle over Huelva".

Questions about everybody are for [Talos](assistant.md), the voice of the room: "Talos, who is lowest on fuel?"

## The settings of the radio

They open with **Settings** at the bottom left.

![The settings of the radio](images/radio-settings.jpg "Voices, names and languages.")

- **Voices** switches the voices of the pilots off and on.
- **The assistant speaks, It tells by itself, Its name, It calls you:** these are about [Talos](assistant.md#its-settings).
- **You speak** is your language. The window of a release understands English, Spanish, German and French. The short orders are English; the commander takes the others.
- **Understand speech on this computer** decides where your voice goes. See below.
- **Crackle of the radio** is the click and hiss around each call. It adds nothing but atmosphere.

### Where your voice goes

In the window of a release, your voice never leaves your computer.

In a browser it depends on the setting **Understand speech on this computer**. With it, nothing leaves your computer either, and the browser downloads the language the first time. Without it, the browser sends what you say to its own speech service, which is Google's for Chrome. Where a browser cannot do it on your computer, the setting is grey.

## If nobody hears you

- **The first order takes a few seconds longer** in the window. After that it is quicker.
- **It gets the names wrong.** Say them slowly. Names like Viper, Falcon or Eagle work better than codes.
- **The browser never asked for the microphone**, or you said no. Allow it next to the address of the page.
- **Hold to talk is grey.** This browser does not understand speech. Chrome and Edge do.
- **You opened the page from another computer.** Microphones only work on `localhost` and `https` addresses.
- **All answers are only in writing.** The browser has no voices, and the settings say so. The window of a release brings its own. On Linux a browser may need a package such as `speech-dispatcher`.

Writing works everywhere, always.
