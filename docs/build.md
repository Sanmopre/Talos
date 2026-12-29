# Build it yourself

You only need this if you want to change something. To just use TALOS, [download a release](start.md).

## On Linux

You need CMake 3.22 or later, Ninja, a C++17 compiler, and Node 22 for the commander and the tests.

```sh
git submodule update --init            # JSBSim 1.3.1
tools/get-sen.sh                       # sen 0.7.2 into .sen/
cmake -S . -B build -G Ninja -Dsen_DIR="$(ls -d "$PWD"/.sen/sen-*)/cmake/sen"
cmake --build build
./run.sh
```

Then open <http://localhost:8080/talos/>. If you want the window instead of your browser, use this in place of `run.sh`:

```sh
npm ci --prefix app && npm start --prefix app
```

You can even watch a scenario without any page: `node tools/play.js`, or `node tools/play.js display`.

## On Windows

You need Visual Studio 2022 with C++ and CMake, and Git Bash to run `tools/get-sen.sh`.

```sh
cmake -S . -B build -Dsen_DIR=<sen>/cmake/sen
cmake --build build --config Release
```

Then make a release folder as below, and start the `TALOS.exe` in it.

## Make a release

```sh
npm ci --omit=dev --prefix commander
npm ci --prefix app && npm run pack --prefix app      # the window
tools/get-speech.sh                                   # what it needs to hear and to speak, 280 MB
cmake --install build --prefix <folder>               # everything in one folder
cpack --config build/CPackConfig.cmake                # the zip or tar.gz
```

GitHub does the same for every pull request and tests the unpacked result on both systems. When `main` gets a new version number in [CMakeLists.txt](../CMakeLists.txt), it publishes the release as well.

## Run the tests

```sh
ctest --test-dir build -j 4 --output-on-failure
```

All of them take about half an hour. With `-LE e2e` you leave out the ones that start the whole program. What each of them does is in [plan and design](../planning.md#tests).

## Change this documentation

The pages are the Markdown files in [docs/](../docs). To see them in the look of this site while you write:

```sh
pip install -r tools/site/requirements.txt
mkdocs serve
```

Then open <http://localhost:8000>. GitHub publishes the site again whenever `main` changes.
