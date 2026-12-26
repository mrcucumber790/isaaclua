#!/usr/bin/env python3
"""Checks src/shaders.lua on mods' shaders.xml files: compiles the rewritten GLSL with glslangValidator and draws the
original and the rewritten shader with OpenGL (EGL, a software renderer will do), comparing the pictures.

    tools/shaders/check.py <hostlua> shaders.xml...

hostlua is build/host/rp_lua of test/run.sh. Needs glslang-tools and the Python packages moderngl and numpy."""
import os
import re
import subprocess
import sys
import tempfile

import moderngl
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "../../src/shaders.lua")
W, H = 240, 136
STANDARD = [("Position", 3), ("Color", 4), ("TexCoord", 2), ("RenderData", 4), ("Scale", 1)]
# what PC puts before a source that doesn't start with '#'
PC_HEAD = "#version 120\n#ifndef GL_ES\n#define lowp \n#define mediump \n#define highp \n#endif\n#line 1\n"


def translate(hostlua, xml):
    out = subprocess.run([hostlua, os.path.join(HERE, "dump.lua"), SRC, xml], capture_output=True, text=True, check=True).stdout
    for part in out.split("\x01")[1:]:
        name, params, passes, why, *src = part.split("\x02")
        params = [(p.split(":")[0], int(p.split(":")[1])) for p in params.split(",") if p]
        yield name, params, passes == "true", why, [s.strip("\n") if len(s) < 12 else s for s in src]


def compiles(vertex, fragment):
    with tempfile.TemporaryDirectory() as d:
        files = [os.path.join(d, "a.vert"), os.path.join(d, "a.frag")]
        for f, s in zip(files, (vertex, fragment)):
            with open(f, "w") as h:
                h.write(s)
        r = subprocess.run(["glslangValidator", "-l", *files], capture_output=True, text=True)
        return r.returncode == 0, r.stdout


def draw(ctx, vertex, fragment, columns, data, block):
    prog = ctx.program(vertex_shader=vertex, fragment_shader=fragment)
    matrix = np.array([[2 / W, 0, 0, 0], [0, -2 / H, 0, 0], [0, 0, 1, 0], [-1, 1, 0, 1]], "f4").tobytes()
    if block:
        prog["ProjectionMatrix"].binding = 0
        uniforms = ctx.buffer(matrix)
        uniforms.bind_to_uniform_block(0)
    elif "Transform" in prog:
        prog["Transform"].write(matrix)
    buffers = [(ctx.buffer(data[n].astype("f4").tobytes()), "%df" % size, n)
               for n, size in columns if n in prog and isinstance(prog[n], moderngl.Attribute)]
    vao = ctx.vertex_array(prog, buffers)
    target = ctx.simple_framebuffer((W, H), 4)
    target.use()
    target.clear()
    vao.render(moderngl.TRIANGLE_STRIP)
    return np.frombuffer(target.read(components=4), "u1").astype(int)


def main():
    hostlua, files = sys.argv[1], sys.argv[2:]
    ctx = moderngl.create_standalone_context(backend="egl")
    y, x = np.mgrid[0:H, 0:W]
    picture = np.stack([x * 255 // W, y * 255 // H, (x // 16 + y // 16) % 2 * 255, np.full_like(x, 255)], -1).astype("u1")
    ctx.texture((W, H), 4, picture.tobytes()).use(0)
    plain = picture[::-1].astype(int).ravel()  # GL reads from the bottom up
    rng = np.random.default_rng(1)
    bad = 0
    for xml in files:
        print(xml)
        for name, params, passes, why, src in translate(hostlua, xml):
            if why:
                print("  %s: not translated: %s" % (name, why))
                continue
            vertex, fragment, *original, idle = src
            ok, log = compiles(vertex, fragment)
            if not ok:
                bad += 1
                print("  %s: DOES NOT COMPILE\n%s" % (name, log))
                continue
            original = [s if s.lstrip().startswith("#version") else PC_HEAD + s for s in original]
            worst = 0
            size_all = sum(size for _, size in params)
            some = [((i + 1) * 0.37 + 0.11) % 1 for i in range(size_all)]  # as in dump.lua
            for values, claim in [([0.0] * size_all, idle[:1] == "1"), (some, idle[1:] == "1")] + [(rng.random(size_all), False)] * 3:
                data = {"Position": np.array([[0, 0, 0], [W, 0, 0], [0, H, 0], [W, H, 0]]),
                        "Color": np.tile([1, .9, .8, 1], (4, 1)), "TexCoord": np.array([[0, 0], [1, 0], [0, 1], [1, 1]]),
                        "RenderData": np.tile([W, H, W, H], (4, 1)), "Scale": np.full((4, 1), 2.0)}
                if claim:
                    data["Color"] = np.ones((4, 4))
                at = 0
                for n, size in params:
                    data[n] = np.tile(values[at:at + size], (4, 1))
                    at += size
                a = draw(ctx, *original, STANDARD + params, data, False)
                # desktop GL matches blocks by name; the Switch, like the game's own OUTPUT / INPUT, by place
                b = draw(ctx, vertex, fragment.replace("in INPUT", "in OUTPUT"), STANDARD + params, data, True)
                worst = max(worst, abs(a - b).max())
                if claim:  # said to change nothing: the picture itself has to come out
                    worst = max(worst, abs(b - plain).max())
            bad += worst > 0
            state = {"11": "never changes the picture", "10": "rests at zero", "00": "always changes the picture"}.get(idle, idle)
            print("  %s: largest difference %d of 255%s" % (name, worst, ", gives the picture back" if passes else ", " + state))
    sys.exit(bad > 0)


main()
