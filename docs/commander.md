# The commander

Short orders need no thinking, and TALOS understands them by itself. But sometimes you want to talk as you would to a person: "Blue team, climb to 25,000 feet and circle over Innsbruck." For that there is the commander.

It is a small program next to TALOS that asks a language model what you meant. Which model is up to you. It can be Claude, or one that runs on your own computer.

![An order that needs a language model, carried out by Qwen 3.5 4B on the same computer](images/commander.jpg "Both aircraft at their altitude, turning towards Innsbruck. The model behind it is Qwen 3.5 4B, on the same computer. The picture is from before the map became dark.")

The commander takes what the [short orders](radio.md) cannot: several steps, places by name, questions, other languages. It speaks as [Talos](assistant.md), who does the simpler things without it. Next to **Radio** you see which model is listening, or **short orders only** when there is none.

## What happened in that picture

1. The page did not understand "circle over Innsbruck", so it passed the order on.
2. The model got the order together with the picture of the moment: all aircraft, where they are and what they do.
3. It gave the commands for climbing and circling. Where Innsbruck is, it knew by itself.
4. The circle was too small for the speed, and the pilots said so by radio. The model tried again with a larger one.
5. In the end it said what was done: "Blue team climbing to 25,000 ft and now circling over Innsbruck with a 10 km radius."

Step 4 is the interesting one. **The model gives orders, and nothing else.** It never touches the controls, and the pilots may refuse it like anybody else. If it is slow or gone, they go on with their last order. When it sends two aircraft over the same point, they get altitudes 1000 ft apart.

It also commands [ships and ground vehicles](ships-and-vehicles.md), and fills the sea with civilian ones. It can use the page too: show an aircraft, start a scenario, record. And with each order it hears what happened in the last five minutes, so you can ask it about that.

## Choosing the model

Write one of these as `use` in [config/commander.json](../config/commander.json):

| `use` | Model | Needs |
|---|---|---|
| `claude` | Claude Opus 5.6 through the Claude API. The default | `ANTHROPIC_API_KEY` |
| `ollama` | One on your computer, in [Ollama](https://ollama.com) | Nothing else |
| `lmstudio` | One on your computer, in [LM Studio](https://lmstudio.ai) | Nothing else |
| `other` | Any with an API like the chat completions of OpenAI: llama.cpp, vLLM, or a service on the internet | Its `url` and `model` |

In a [release](start.md), `TALOS.exe` or `./talos` then starts the commander too, as long as the key is there if one is
needed. In the repository start it yourself, next to TALOS:

```sh
cd commander
npm install        # only for Claude
node main.js
```

Each service has these settings. `--use`, `--url`, `--model`, `--effort` and `--context` on the command line come before the file.

| Setting | What |
|---|---|
| `api` | `anthropic` or `openai`: how to talk to it |
| `url` | Where it is, up to and including `/v1` |
| `model` | The name of the model, as its server knows it |
| `context` | How many tokens the model can keep in mind, as set in its server. A new conversation begins before it is full |
| `effort` | How long the model may think, where it knows that setting. `none`, as set for Ollama, answers fastest |
| `keyVariable` | The environment variable with the key, if it needs one. Never write the key itself in the file |

### A model on your computer, with Ollama

1. Install [Ollama](https://ollama.com) and get a model that can call tools: `ollama pull qwen3.5:9b`.
2. Give it a larger memory than it takes by default, in its settings or with `OLLAMA_CONTEXT_LENGTH=32768 ollama serve`. **Do not skip
   this:** each order comes with all commands and all aircraft, about 9,000 tokens for five aircraft. With less room, the beginning is
   cut off without a word, and the model does not know what to do.
3. Write `"use": "ollama"` in `config/commander.json`, and the name of your model if it is another one.

Without a graphics card the first order takes minutes, and the next ones about one. The picture above was made that way.
Models this small do best with one thing at a time.

LM Studio works the same way: load a model with a context of 32,000 tokens, start its server, and copy its name. LM Studio itself has not been
tried yet. The server of llama.cpp wants port 8080 like TALOS, so give it another one.

### Claude

Set `ANTHROPIC_API_KEY`, or sign in with `ant auth login`
([ant CLI](https://platform.claude.com/docs/en/cli-sdks-libraries/cli/quickstart)) and start the release with `--commander`. Opus 5.6 needs an
account with 30-day data retention. Orders are billed to your account.

## What goes where

With each order the model gets the names, positions and tasks of all aircraft and contacts, the weather, the time, what happened lately, who is picked on the page, and how
Talos calls you. With a model on your own computer, that
stays there. Your voice never goes to the model, only the text: see [the settings of the radio](radio.md#where-your-voice-goes).

## When it does not work

It usually tells you what is wrong:

| The commander says | Then |
|---|---|
| That one is beyond me without a language model | No commander is running, or it has no model |
| I cannot reach the model at ... | Start the server of the model, and check `url` |
| ... says: model not found | `model` has to be written as the server knows it: `ollama list` shows the names |
| ... does not accept the key, I cannot sign in | The key is missing or wrong |
| This order took too many steps | The model went in circles. Say it in smaller pieces, or take a larger model |

It answers, but no aircraft does anything: the model cannot call tools, or its context is too small. The window of the commander shows every
command that the model gives.

## Another kind of API

[commander/services.js](../commander/services.js) says what a service has to offer: a conversation to which text and results are added, and which
gives answers and calls. Add a file in `commander/services/` and its name to the list there. A commander in another language
connects through sen: see [`commandManager`](bus.md#commanding-it).
