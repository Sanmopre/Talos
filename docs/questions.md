# Questions and answers

## Starting

**Windows warns me about an unknown publisher.**

The program is not signed. Choose *More info*, then *Run anyway*. If you want to be sure that your download is complete, compare it with `SHA256SUMS` in the [release](https://github.com/Sanmopre/sen-jsbsim/releases).

**Why is the download so large?**

Because everything is inside: a browser engine for the window, twelve flight models, and the parts that hear and speak without the internet.

**It is slow, or it looks plainer than in the pictures.**

Then your computer probably draws without a graphics card. TALOS notices that and leaves out the glass and what moves by itself. Switching off single [effects](effects.md) can help too.

**Can others open the page from their own computer?**

Yes, if you [allow it](start.md#in-your-browser-instead). There is no password, so only do it on a network that you trust. Their microphones will not work there, but writing does.

## Flying

**Why does the pilot refuse?**

It tells you: too little height, the wrong aircraft, something broken. The answer is in the menu, in the radio and in your ears.

**Can they take off and land?**

Yes, at the airports of the world: see [Runway](orders.md#runway). They do not taxi. A glider, or an aircraft whose engines have all failed, comes down gently wherever it is, and is gone then.

**Why does it not want to take off again after landing?**

The rest of the runway is too short, and it cannot turn round on the ground. Remove it and add another one at the beginning of the runway.

**An aircraft flew through a mountain.**

The pilots know the ground [only from Iris](iris.md#mountains). Without it, keep them high over the Alps.

**Two aircraft collided. Is that a bug?**

Probably not. Collisions are real here, and in a fight with many it happens now and then, though rarely.

**Do missiles do anything?**

They look good. They are effects as in a video game: made-up numbers, and nobody is harmed.

## Talking

**Nobody hears me.**

There is [a list for that](radio.md#if-nobody-hears-you).

**Does my voice go to somebody else?**

Not in the window of a release. In a browser it [depends on a setting](radio.md#where-your-voice-goes).

**Do I need an account with an AI service?**

No. Short orders and Talos work without any language model. For free speech you can use [Claude or a model on your own computer](commander.md).

**The model answers, but no aircraft does anything.**

Either it cannot call tools, or its context is too small. [Give it more memory](commander.md#a-model-on-your-computer-with-ollama), which is easy to miss.

## Connecting

**Iris, or my own program, does not see the aircraft.**

Take the `#` away in front of the two lines about `ether` in [config/talos.yaml](../config/talos.yaml), and start again.

**On Windows it still does not.**

Now and then a program there does not see another one, and starting them again helps. If it stays that way, look at [the port](bus.md#when-windows-refuses-the-port).

**The live video from Iris stays black.**

The window says what it waits for. If Iris runs on another computer, it needs [the address of this one](iris.md#live-video).

**I have two copies of TALOS on one network.**

Give their aircraft different names. sen hides the second of two objects with the same name.

## What has not been tried yet

TALOS is young and was tested mostly by machines, on computers without a graphics card. It would be dishonest not to say what nobody has confirmed so far:

- a real microphone with a person's voice, and a real gamepad,
- a real graphics card,
- live video from an Iris with a graphics card, or on another computer,
- Cesium ion with a real token,
- LM Studio, and Claude with a real key.

If you try one of these, [tell us how it went](https://github.com/Sanmopre/sen-jsbsim/issues), also when it simply worked.
