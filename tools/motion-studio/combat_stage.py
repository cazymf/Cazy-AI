"""Painted terrace, Lantern port and neutral review floor for CAI Fight Studio.

All geometry, vertex colours and lights are generated locally. Coordinates
are in metres. The floor is at z=0 in each environment. No image plates.
"""
from math import cos, sin, tau, pi, radians, floor
from random import Random
from functools import lru_cache
import bpy
from mathutils import Vector


@lru_cache(maxsize=256)
def rgb(value):
    def lin(v):
        t = v/255.
        return t/12.92 if t <= .04045 else ((t+.055)/1.055)**2.4
    return tuple(lin(int(value[i:i+2], 16)) for i in (0, 2, 4)) + (1.,)


def blend(a, b, f):
    a = rgb(a) if isinstance(a, str) else a
    b = rgb(b) if isinstance(b, str) else b
    return tuple(i + (j-i)*f for i, j in zip(a, b))


def collection(name):
    result = bpy.data.collections.new(name)
    bpy.context.scene.collection.children.link(result)
    return result


def _paint(name, lighting):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    mat.diffuse_color = rgb("82869B" if lighting else "B8D6E9")
    nodes, links = mat.node_tree.nodes, mat.node_tree.links
    nodes.clear()

    def node(key, x, y=0):
        obj = nodes.new("ShaderNode"+key)
        obj.location = (x, y)
        return obj
    attribute = node("VertexColor", -100, 260)
    attribute.layer_name = "Paint"
    output = node("OutputMaterial", 580)
    emit = node("Emission", 340)
    links.new(emit.outputs[0], output.inputs[0])
    if not lighting:
        links.new(attribute.outputs["Color"], emit.inputs[0])
        return mat
    shader = node("BsdfDiffuse", -700)
    shader.inputs["Color"].default_value = (1.,1.,1.,1.)
    toon = node("ShaderToRGB", -490)
    links.new(shader.outputs[0], toon.inputs[0])
    ramp = node("ValToRGB", -284)
    ramp.color_ramp.interpolation = 'EASE'
    dark, lit = ramp.color_ramp.elements
    dark.position, dark.color = .59, (.45, .49, .64, 1.)
    lit.position, lit.color = .94, (1., 1., 1., 1.)
    links.new(toon.outputs[0], ramp.inputs[0])
    product = node("MixRGB", 80)
    product.blend_type = "MULTIPLY"
    product.inputs[0].default_value = 1.
    links.new(attribute.outputs["Color"], product.inputs[1])
    links.new(ramp.outputs[0], product.inputs[2])
    links.new(product.outputs[0], emit.inputs[0])
    return mat


class Paint:
    """Batch many independent marks into a single editable mesh."""
    def __init__(self):
        self.faces, self.verts, self.colors = [], [], []

    def poly(self, points, color):
        i = len(self.verts)
        self.verts.extend(points)
        self.faces.append(tuple(range(i, i+len(points))))
        if isinstance(color, list):
            self.colors.extend(rgb(v) if isinstance(v, str) else v for v in color)
        else:
            self.colors.extend([rgb(color) if isinstance(color, str) else color] * len(points))

    def box(self, x, y, z, w, d, h, col, top=None, shade=None):
        a, b, c, t = x-w*.5, x+w*.5, y-d*.5, y+d*.5
        lo = [(a,c,z), (b,c,z), (b,t,z), (a,t,z)]
        hi = [(p,q,z+h) for p,q,_ in lo]
        self.poly(hi, top or col)
        self.poly(lo[::-1], shade or col)
        for i in range(4):
            self.poly([lo[i-1],lo[i],hi[i],hi[i-1]], col if i%2 else shade or col)

    def close(self, name, parent, material):
        data = bpy.data.meshes.new(name)
        data.from_pydata(self.verts, [], self.faces)
        data.materials.append(material)
        colors = data.color_attributes.new("Paint", "FLOAT_COLOR", "POINT")
        colors.data.foreach_set("color", [v for c in self.colors for v in c])
        data.update()
        obj = bpy.data.objects.new(name, data)
        parent.objects.link(obj)
        return obj


def _circle(r, a, z):
    return (r*sin(a), r*cos(a), z)


def _sky(group, paint):
    sky = Paint()
    gradient = [(-25., "FFDAB1"), (-3., "FFE4C3"), (5., "FFEEE0"), (14., "FBDED4"),
                (26., "9DD5E7"), (50., "568BC4"), (105., "40619A")]
    for n in range(96):
        l, r = (n-48)*tau/96, (n-47)*tau/96
        for (z0, c), (z1, d) in zip(gradient, gradient[1:]):
            sky.poly([_circle(104, l, z0), _circle(104, r, z0), _circle(104, r, z1),
                      _circle(104, l, z1)], [c,c,d,d])
    # A small setting sun. It is well behind the nearest snowfields.
    for dist, radius, tint in ((99., 8.4, "FFDDAD"), (98., 7.6, "FFFDEE")):
        sky.poly([(-.244*dist+radius*cos(i*tau/72),dist, .157*dist+radius*sin(i*tau/72))
                  for i in range(72)], tint)
    rng = Random(9283)
    for j in range(55):
        y = 75. + j*.091
        cx, z = rng.uniform(-106, 106), rng.uniform(2.9, 34)
        ht, w = rng.uniform(.13, 1.45), rng.uniform(4., 22.)
        color = blend("FFF6DE", "EADCE5", min(z/42.,1.))
        for k in range(rng.randrange(2, 6)):
            z0 = z + rng.uniform(-1., 1.)*ht
            x = cx + rng.uniform(-.5, .5)*w
            h = ht * rng.uniform(.1, .85)
            l = w * rng.uniform(.26, 1.)
            sky.poly([(x-l,y,z0), (x-l*.1,y,z0+h), (x+l,y,z0+h*.65),
                      (x+l*.3,y,z0+h*.25), (x+l*.08,y,z0-.11*h)], color)
    sky.close("01   Amber hour", group, paint)


def _ridges(group, paint):
    # Faceted peaks share summit positions but have different apparent
    # heights at different camera angles. Fog lightens the bases.
    rng = Random(42361)
    for layer, (r, color, light, floor_col) in enumerate((
            (63., "ADC4D5", "D5D7DD", "FFE3C4"),
            (43., "91ABC3", "C1CED8", "FFDFC5"),
            (29., "748FAF", "95AEC7", "EBCEBE"),
            (18., "596D91", "8392AD", "C9B8BB"))):
        hill = Paint()
        peaks = []
        divisions = 104
        for i in range(divisions):
            a = (i-divisions//2)*tau/divisions
            silhouette = .083 + .045*sin(8*a+3*layer) + .035*cos(19*a+layer*2.8)
            silhouette += (.4+abs(sin(2*a)))*rng.uniform(-.03,.098)
            z = .25+r*(silhouette-layer*.028)
            peaks.append(_circle(r+rng.uniform(-1.,1.), a, z))
        for i, summit in enumerate(peaks):
            left = peaks[i-1]
            right = summit
            shade = light if left[2] < right[2] else color
            root = [(p[0],p[1],-r*.18) for p in (left,right)]
            hill.poly([left,right,root[1],root[0]], [shade,shade,floor_col,floor_col])
            if layer <= 1 and max(left[2],right[2]) > r*.138:
                b = rng.uniform(.4,.85)
                low = (1.-b)*left[2]+b*right[2]-r*.022
                hill.poly([(x*.999,y*.999,z) for x,y,z in (left,right)]+[
                    ((left[0]*(1-b)+right[0]*b)*.999,(left[1]*(1-b)+right[1]*b)*.999,low)],
                    "EBDDD3" if shade == color else "FFF1DE")
        hill.colors = [blend(c,"FDE8DC",.17+.16*max(0.,1-p[2]/5.))
                       for p,c in zip(hill.verts,hill.colors)]
        hill.close("02   Ridge %02d" % layer, group, paint)


def _spire(mesh, x, y, base, scale, tiers, wall, roof, edge):
    # Open watch pavilions, with three distinct depth layers per eave.
    def pt(a, b, h):
        return (x+scale*a, y+scale*b, base+scale*h)
    def cube(cx, cy, h, w, d, height, c):
        mesh.box(*pt(cx,cy,h), w*scale, d*scale, height*scale, c, edge, roof)
    cube(0.,0.,-6.,1.8,1.65,6.18,wall)
    cube(0.,0.,0.,2.1,1.96,.18,roof)
    z = .18
    for level in range(tiers):
        k = 1-level*.115
        cube(0.,0.,z,1.44*k,1.24*k,.92,wall)
        cube(0.,0.,z+.23,1.49*k,1.3*k,.44,roof)
        for s in (-1., 1.):
            for n in range(-2,3):
                cube(n*.292*k, s*.68*k, z, .051, .05, .97,wall)
        for w,b in ((1.09,0.),(1.04,.1),(.8,.24),(.60,.39),(.47,.49)):
            cube(0.,0.,z+.82+b,2*w*k,1.7*w*k,.095,roof)
        for s in (-1,1):
            mesh.poly([pt(s*t*k,-.94*k,z+h) for t,h in
                       ((.15,.91),(.87,.85),(1.24,1.11),(.95,1.06),(.39,1.23))], roof)
            mesh.poly([pt(s*t*k,-.96*k,z+h) for t,h in
                       ((0,.82),(.87,.82),(1.21,1.12),(.88,.89),(0,.86))], edge)
        z += 1.25
    cube(0.,0.,z,.19,.19,.4,roof)
    if tiers >= 3:
        cube(0.,0.,z,.055,.055,.86,roof)


def _city(group, paint):
    rng = Random(5614)
    mesh = Paint()
    for rank in range(2):
        for n in range(-14,15):
            if (n*3 + rank)%5 in (0,3):
                continue
            x = n*1.56 + rng.uniform(-.42,.42)
            y = 14.-rank*3.+rng.uniform(-1.,1.)
            z = rng.uniform(-1.6,.07)
            _spire(mesh,x,y,z,rng.uniform(.31,.64),rng.choice([1,1,2,3]),
                   "C6ADB3" if not rank else "AB9DAA", "938CA5" if not rank else "807F98", "E1BDA8")
    _spire(mesh,-4.6,8.8,-.44,1.01,4,"CC9D91","847B91","F4C4A8")
    _spire(mesh,5.2,9.4,-.7,.88,3,"CF9E92","897B94","F1BD96")
    mesh.colors = [blend(c,"F4DBD0",.15 if p[1]<10 else .39)
                   for p,c in zip(mesh.verts,mesh.colors)]
    mesh.close("03   High city",group,paint)

def _ring(mesh, inner, outer, z, col, count=144, start=0., stop=tau):
    for i in range(count):
        a, b = start+(stop-start)*i/count, start+(stop-start)*(i+1)/count
        mesh.poly([_circle(inner,a,z), _circle(inner,b,z),
                   _circle(outer,b,z), _circle(outer,a,z)], col)


def _floor(group, paint, simple):
    tiles = Paint()
    if simple:
        tiles.poly([(-70,-70,-.003),(70,-70,-.003),(70,70,-.003),(-70,70,-.003)], "CCD0D7")
        for i in range(-12,13):
            p = i*.5
            tiles.poly([(p,-6,0),(p+.003,-6,0),(p+.003,6,0),(p,6,0)], "BAC0CA")
            tiles.poly([(-6,p,0),(6,p,0),(6,p+.003,0),(-6,p+.003,0)], "BAC0CA")
        tiles.close("Floor   50 cm grid", group, paint)
        return
    rng = Random(8908)
    tiles.poly([(-9,-7,-.003),(9,-7,-.003),(9,5.2,-.003),(-9,5.2,-.003)],"A58680")
    for row in range(-11,8):
        for col in range(-8,8):
            x, y = col*1.08 + .54*(row%2), row*.65
            base = blend("E0B498","F3D8B2",rng.uniform(.25,.96))
            left, right = x+.002, x+1.078
            back = y+.647
            tiles.poly([(left,y,0),(right,y,0),(right,back,0),(left,back,0)],base)
            tiles.poly([(left,y,.0004),(right,y,.0004),(right,y+.007,.0004),
                        (left,y+.007,.0004)], "F6DCB7")
            for _ in range(4):
                xx, yy = x + rng.uniform(.02,.90), y+rng.uniform(.04,.62)
                tiles.poly([(xx,yy,.0005),(xx+rng.uniform(.015,.11),yy,.0005),
                            (xx+.026, yy+rng.uniform(.003,.009),.0005)],blend(base,"967681",.12))
    for inner, width, col in ((1.42,.012,"986F64"),(1.463,.072,"8D6260"),(1.546,.013,"FFF1BF"),
                               (1.573,.008,"B58371"),(3.5,.22,"8D6260"),(3.78,.035,"A87C6A")):
        _ring(tiles, inner, inner+width, .0014, col)
    for i in range(48):
        a = (i+.5)*tau/48
        long = i%6 == 0
        _ring(tiles, 1.467,1.526,.002, "EBC28D",3,a-.038,a+.038)
        if not i%2:
            tiles.poly([_circle(t,a+u,.002) for t,u in (
                (1.427,0.),(1.36,.024),(1.13 if long else 1.27,0.),(1.36,-.024))],"B48167")
    tiles.close("04   Bronze compass",group,paint)


def _balcony(group,paint):
    rail = Paint()
    rail.box(0,4.62,-.64,17.,.5,.74,"594B66","B7897D","614F68")
    rail.box(0,4.59,.10,17.,.41,.065,"A17775","EDC09A","735C71")
    for n in range(-8,9):
        x = n*1.02
        rail.box(x,4.62,.16,.147,.147,.44,"845B5F","FFC988","634F65")
        rail.box(x,4.62,.58,.21,.21,.068,"AA745B","F2C586","815D5A")
    for z in (.26,.48):
        rail.box(0,4.62,z,16.7,.09,.047,"975F59","E9AE81","784F55")
    for direction in (-1.,1.):
        for j in range(2):
            x, y = (4.21+j*2.64)*direction,4.28-.75*j
            rail.box(x,y,.0,.2,.2,.25,"66546B","A88074")
            rail.box(x,y,.25,.095,.095,2.72,"82454F","F3BB71","674057")
            rail.box(x,y,2.81,.76,.08,.056,"B2765B","F2BF7C")
            rail.box(x,y,2.97,.16,.16,.07,"C79052","FADB78")
            def flag(u, z):
                return x+.22*u+direction*.058*sin(z*9), y-.14+.028*cos(4.*u+3*z), z
            for i in range(27):
                z = 2.81-.058*i
                for a,b,base in ((-1.,-.94,"EDA967"),(-.94,.94,"B84446"),(.94,1.,"EDA967")):
                    shade = blend(base, "8D5465", .28+.11*sin(i*.7))
                    rail.poly([flag(a,z),flag(a,z-.058),flag(b,z-.058),flag(b,z)],shade)
            for a, b, c in ((.62,.28,"F4B566"),(.42,.18,"B54546"),(.23,.1,"FCDB84")):
                quad = [flag(0.,2.15+b),flag(-a,2.15),flag(0.,2.15-b),flag(a,2.15)]
                rail.poly([(u,v-.056*(1.-a),z) for u,v,z in quad], c)
    rail.close("05   Vermilion banners",group,paint)


def _lighting(scene, parent, plain):
    scene.world = bpy.data.worlds.new("Soft sky")
    scene.world.color = (.36,.42,.50)
    scene.world.use_nodes = True
    bg = scene.world.node_tree.nodes.get("Background")
    bg.inputs[0].default_value = (.38,.44,.58,1.)
    bg.inputs[1].default_value = .36 if plain else .26
    for name, kind, pos, energy, softness, color in (
            ("Key", "SUN", (-3.,-4.,6.), 2.4, .042, (1.,.89,.77)),
            ("Sky fill", "AREA", (2.8,-2.,2.5), 62, 4., (.57,.81,1.)),
            ("Sun edge", "AREA", (-1.2,2.5,3.6), 153, 2.9, (1.,.72,.51))):
        data = bpy.data.lights.new(name, kind)
        data.energy, data.color = energy, color
        if kind == "SUN":
            data.angle = softness
        else:
            data.shape, data.size, data.use_shadow = 'DISK', softness, False
        lamp = bpy.data.objects.new(name,data)
        parent.objects.link(lamp)
        lamp.location = pos
        lamp.rotation_euler = (Vector((0.,0.,.8))-lamp.location).to_track_quat('-Z','Y').to_euler()


def dress(scene, stage):
    if stage == "lantern":
        from combat_lantern import lantern_port
        lantern_port(scene)
        return
    if stage not in ("terrace", "neutral"):
        raise ValueError("Choose the terrace, lantern or neutral stage.")
    plain = stage == "neutral"
    group = collection("Stage   /   " + ("Measurement" if plain else "Solstice terrace"))
    _lighting(scene, group, plain)
    _floor(group, _paint("Stones and inlay", True), plain)
    if not plain:
        paint = _paint("Hand-painted scenery", False)
        _sky(group, paint)
        _ridges(group, paint)
        _city(group, paint)
        _balcony(group, paint)
