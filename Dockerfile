# Ubuntu development image for unix-shell.
# Used to build and test every feature on real Linux with real GCC and Valgrind.
FROM ubuntu:24.04

# Don't let apt stop and ask questions during the build.
ENV DEBIAN_FRONTEND=noninteractive

# build-essential = gcc, make, libc headers. valgrind = memory checker.
# python3-pytest runs the shell tests.
RUN apt-get update \
    && apt-get install -y --no-install-recommends build-essential valgrind python3-pytest \
    && rm -rf /var/lib/apt/lists/*

# The repo is mounted here by `make docker-shell` / `make docker-test`.
WORKDIR /work

CMD ["bash"]
