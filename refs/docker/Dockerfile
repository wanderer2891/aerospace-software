# Dockerfile - cse (the CubeSat ADCS sim) on Linux, running many noise seeds
# in parallel. Build it with build_image.ps1 / build_image.sh, which stage
# the context (cse sources, the generated model code and the 7 MATLAB headers
# it needs: no MATLAB, no licence, inside the image).
#
# WHY a container: a Monte Carlo campaign is only worth something if anyone
# can rerun it bit for bit. The image pins the OS, compiler and libm, so
# "seed 17 gave hash X" stays true on any machine with Docker. It is also
# the unit a CI job or a batch farm runs (no Kubernetes needed: one host,
# many cores, xargs -P).
#
# The MATLAB headers are MathWorks files: keep the image local or in a
# private registry, do not publish it.

# --- Build stage: compile, then run the tests; a failing test fails the build.
FROM ubuntu:24.04 AS build
RUN apt-get update \
 && apt-get install -y --no-install-recommends g++ make \
 && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY . .
# A Windows checkout (core.autocrlf) has CRLF Makefiles and scripts: make and
# sh on Linux want LF.
RUN find . -type f \( -name Makefile -o -name '*.mk' -o -name '*.sh' \) -exec sed -i 's/\r$//' {} +
WORKDIR /src/refs/sim/cse
RUN make MATLAB_ROOT=/src/matlab all \
 && make MATLAB_ROOT=/src/matlab test

# --- Run stage: the binary and the campaign script only.
FROM ubuntu:24.04
COPY --from=build /src/refs/sim/cse/build/cse /usr/local/bin/cse
COPY --from=build /src/refs/docker/run_seeds.sh /usr/local/bin/run_seeds
RUN chmod +x /usr/local/bin/run_seeds
WORKDIR /out
ENTRYPOINT ["run_seeds"]
CMD ["--seeds", "1-8"]
