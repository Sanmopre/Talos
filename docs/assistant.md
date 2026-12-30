# Talos, the voice of the room

Every operations room has somebody who keeps the overview. Here it is Talos. It watches the aircraft, answers your questions, works the page for you, passes your orders on to the pilots, and speaks up when something happens.

![Talos has been asked for a status report and answers above its sign](images/assistant.jpg "A status report, spoken and written above its sign.")

It has a calm British voice and a sign at the bottom right. It answers to **Talos** and to **Jarvis**, and you can give it a name of your own.

Hold ++t++, **Hold to talk** or the sign itself, speak, and let go. Or write to it in the field of the radio. Nothing on this page needs a language model, except where it says so.

## Whom you talk to

| You say | Who answers |
|---|---|
| "Talos, ..." | Talos. If it is an order for a pilot, Talos passes it on, and the pilot answers as well |
| "Viper one, ..." | The pilot, [by radio](radio.md) |
| Neither | The pilots who are chosen, if it is an order for them. Otherwise Talos |

## What it understands

You do not have to learn these by heart. They give you an idea, and "Talos, help" is always there.

| Say | For example |
|---|---|
| Overview | "status report", "what's going on", "any damage?", "what happened?", "how is the weather" |
| Who | "who is lowest on fuel", "who is the fastest", "how many blue aircraft are there", "any contacts?", "who is closest to viper one" |
| One of them | "where is viper two", "what is toro one doing", "how high is herky", "how much fuel does it have left", "tell me about viper one" |
| Look | "show me viper two", "show me the blue team", "show me everybody", "follow herky", "2D map", "take the tour" |
| Effects | "hologram of viper one", "take it apart", "camera on viper two", "show me the whole earth", "effects off" |
| Do | "start the Huelva scenario", "start the air show", "stop the scenario", "record this", "add two F-16s to the red team", "remove herky" |
| Weather | "set the wind to 270 at 30 knots", "make a storm", "calm the wind", "make it rain", "clear the sky" |
| Time of day | "make it sunset", "set the time to 18:30", "stop the clock", "back to the present" |
| [Buildings and lights](buildings-and-lights.md) | "blackout in Sevilla", "lights off at Sevilla airport", "all lights on", "repair all buildings" |
| Failures | "engine fire on viper two", "cut viper one's engine", "repair everything" |
| Fly | "let me fly viper one", "you have control" |
| To a pilot | "tell viper one to climb to 25,000 feet", "have the blue team turn north" |
| Between you | "help", "say that again", "be quiet", "keep me informed", "call me captain", "thank you" |

It follows a conversation. "It" and "them" are whoever you talked about last, so you can ask "who is lowest on fuel?" and then just say "show it".

It is also careful. Before it removes several aircraft it asks, and waits for your "yes".

By itself it speaks and understands English. With a [commander](commander.md), everything that is not in this table goes to the language model, in other languages too. The model then speaks as Talos and knows what happened in the last minutes, so this works as well: "show me whoever is in trouble, and
send the nearest one to help". Without a commander, Talos says that it does not know that.

## What it tells you by itself

![An engine burns, and Talos says so](images/assistant-alarm.jpg "Bad news, calmly delivered.")

- **Trouble**, always: somebody is lost, something breaks, the fuel is gone.
- **What matters**, though not each time in a big fight: missiles and what they reach, somebody on the tail of a rival, low fuel, contacts that come and go.
- **While you fly**, whatever comes at you: "Missile inbound. It is meant for you."

"Be quiet" ends that, and "keep me informed" brings it back.

## Its settings

They are under **Settings** at the bottom left, and this browser remembers them.

| Setting | What |
|---|---|
| Its voice | Whether it speaks. Without it, the answers are only written |
| It tells by itself | What matters, only trouble, or nothing |
| Its name | It always answers to Talos and Jarvis too |
| It calls you | "boss" to begin with. Leave it empty if you do not like to be called anything |

## Where the voice comes from

The window of a release brings its own: George of [Kokoro](https://huggingface.co/hexgrad/Kokoro-82M), who speaks on your computer without the internet. The first answer takes a few seconds longer, because the voice has to be loaded.

In a browser, Talos takes a British voice of your system if there is one, or any other English one.

## For programmers

Everything goes through [`commandManager`](bus.md#commanding-it), and a commander of your own can ask the page for the things in the table with `askPage`. In the code, [requests.js](../web/js/requests.js) has what Talos understands, [assistant.js](../web/js/assistant.js) what it says, and
[happenings.js](../web/js/happenings.js) what happens.
