"""Moonlit ferry port for the CAI audience-side action cameras.

All distances are metres. Painted meshes, lights and motion keys are saved in
the scene. No textures, handlers, drivers, external data or postprocess.
"""
from math import cos, sin, tau, pi, exp, sqrt, hypot
from random import Random

from combat_stage import Paint, blend, collection, _lighting, _paint, _ring


def _light_paint():
    # Pure addition makes overlapping lantern haloes order independent.
    # Separate from the cel materials, with depth testing by opaque scenery.
    mat = _paint("Lantern light / additive falloff", False)
    mat.surface_render_method = 'BLENDED'
    mat.use_transparency_overlap = True
    nodes, links = mat.node_tree.nodes, mat.node_tree.links
    transparent = nodes.new("ShaderNodeBsdfTransparent")
    transparent.inputs[0].default_value = (1., 1., 1., 1.)
    transparent.location = (300, -130)
    add = nodes.new("ShaderNodeAddShader")
    add.location = (510, 0)
    output = next(n for n in nodes if n.type == 'OUTPUT_MATERIAL')
    output.location.x = 720
    links.new(output.inputs[0].links[0].from_socket, add.inputs[0])
    links.new(transparent.outputs[0], add.inputs[1])
    links.new(add.outputs[0], output.inputs[0])
    return mat


def _halo(mesh, x, y, z, size, tint="FF6A28", strength=.43):
    def point(radius, a):
        return (x+size*radius*cos(a), y, z+size*radius*sin(a))
    for i in range(16):
        a, b = i*tau/16, (i+1)*tau/16
        prev = 0.
        root = (x, y, z)
        inner = blend("000000", tint, strength)
        for rad, power in ((.19, .54), (.41, .17), (.68, .034), (1., 0.)):
            outer = blend("000000", tint, strength*power)
            if not prev:
                mesh.poly([root, point(rad,a), point(rad,b)], [inner, outer, outer])
            else:
                mesh.poly([point(prev,a),point(rad,a),point(rad,b),point(prev,b)],
                          [inner,outer,outer,inner])
            inner, prev = outer, rad


def _sky(group, paint):
    rng = Random(12051)
    sky = Paint()
    def at(r, a, z):
        return r*sin(a), r*cos(a), z
    # Saturated horizon with a wide turquoise falloff behind the moon.
    gradient = ((-8., "74609A"), (1., "75619C"), (4., "49589A"),
                (9., "2F4F92"), (15., "183576"), (24., "121F54"),
                (36., "100F36"), (80., "070D29"))
    def tint(a, z, col):
        dist = ((a+.31)*6.5)**2 + ((z-13)/13)**2
        return blend(col, "64CBF5", .67*exp(-dist))
    rows = []
    for (z,c), (h,d) in zip(gradient, gradient[1:]):
        for j in range(4):
            rows.append((z+(h-z)*j/4, blend(c,d,j/4)))
    rows.append(gradient[-1])
    for i in range(-126,126):
        a, b = i*.016, (i+1)*.016
        for (z,c), (h,d) in zip(rows,rows[1:]):
            sky.poly([at(109,a,z),at(109,b,z),at(109,b,h),at(109,a,h)],
                     [tint(a,z,c),tint(b,z,c),tint(b,h,d),tint(a,h,d)])
    for n in range(660):
        a, z = rng.uniform(-1.73,1.73),rng.uniform(3.,45.)
        r = .013+.093*rng.random()**3
        x,y,_ = at(103,a,z)
        tint_star = blend("7287C5","B4F4FF",rng.random())
        for h,w in ((r,r), (r*3,r*.32), (r*.29,r*2.2)) if n%19 == 0 else ((r,r),):
            sky.poly([(x-w,y,z),(x,y,z+h),(x+w,y,z),(x,y,z-h)], tint_star)
    # The disk is perpendicular to the moon bearing, not the camera.
    def lunar(u, v, d):
        return -d*sin(.31)+u*cos(.31),d*cos(.31)+u*sin(.31),11.5+v
    for j in range(72):
        a,b = j*tau/72,(j+1)*tau/72
        sky.poly([lunar(0,0,98),lunar(6.35*cos(a),6.35*sin(a),98),lunar(6.35*cos(b),6.35*sin(b),98)],
                 ["FDFDFA","CBF7FF","CBF7FF"])
    # Lunar seas, picked out in pale wash rather than photo texture.
    moon_rng = Random(625)
    for i in range(22):
        u, v = moon_rng.choice(((-2.9,1.4),(-1.6,3.8),(3.4,-2.8),(-3.4,-1.6)))
        u, v = u+moon_rng.uniform(-1.5,1.3), v+moon_rng.uniform(-1.4,1.1)
        d = min((6.-hypot(u,v))*.72, moon_rng.uniform(.14,1.42))
        if d>.07:
            sky.poly([lunar(u+d*cos(tau*j/8), v+d*(.66*sin(tau*j/8)-.29*cos(tau*j/8)),97.87-.004*i)
                      for j in range(8)],blend("A6EEF7","ECFCFF",moon_rng.uniform(.47,.81)))
    for x,v,w in ((-6.,-2.7,3.3),(-4.8,-3.2,5.4),(5.4,-4.75,4.9)):
        sky.poly([lunar(x+u*w,v+h,97) for u,h in
                  ((-1.,0),(-.54,.15),(.03,.16),(1.,.35),(.29,.035),(-.56,-.05))],"ABCFEA")
    # Broken bands of high cloud trail across the lower limb of the disk.
    for i in range(95):
        a = rng.uniform(-1.68,1.68)
        z = rng.uniform(4,28)
        if -.50<a<-.08 and z>8:
            continue
        x,y,_ = at(77+i*.09,a,z)
        w, h = rng.uniform(2,9), rng.uniform(.12,.68)
        col = blend("5F78B7","273F7C",min(1., z/27))
        for k in range(rng.randint(2,5)):
            x0, z0 = rng.uniform(-.7,.7)*w, z+rng.uniform(-h,h)
            l = w*rng.uniform(.3,1.)
            def pt(u,v):
                return x+(u+x0)*cos(a),y-(u+x0)*sin(a)-k*.05,z0+v*h
            sky.poly([pt(-l,0),pt(-.16*l,.66),pt(.33*l,.42),pt(l,.4),pt(.21*l,.09)], col)
    sky.close("01   Lantern moon", group, paint)

    shore = Paint()
    for rank,(r,base,cap) in enumerate(((62,"666AA4","424F95"),(46,"565990","263F76"))):
        prev = None
        for j in range(-98,99):
            a = j*.019
            lift = .07+.035*sin(a*13+rank)+.029*cos(a*19-2*rank)+rng.uniform(0,.023)
            lift *= 1.-.76*exp(-((a+.32)/.24)**2)
            p = at(r,a,lift*r)
            if prev:
                shore.poly([prev,p,(*p[:2],-.4),(*prev[:2],-.4)], [cap,cap,base,base])
            prev = p
    shore.close("02   Indigo headlands",group,paint)


def _pavilion(mesh, x, y, scale, tiers, facing, distant=False):
    """Swept hip roofs, ridge finials, glazed bays and projecting eaves."""
    index = len(mesh.verts)
    wall,shadow,roof,glaze,ridge,window = (
        ("535387","414579","34386B","515A91","8A7FA3","C39185") if distant else
        ("654069","2D2A50","192544","344C76","96819C","FFAE62"))
    def box(a,b,c,w,d,h,color):
        mesh.box(a,b,c,w,d,h,color,ridge,shadow)
    box(0,0,-.63,1.64,1.39,.84,shadow)
    z = .21
    for level in range(tiers):
        k = 1.-level*.102
        box(0,0,z,1.98*k,1.62*k,.07,roof)
        box(0,0,z+.07,1.47*k,1.32*k,.72*k,wall)
        for s in (-1,1):
            # Glazed rectangles are clipped into bays by the timber frame.
            for i in range(-2,3):
                tint = window if (i+level)%4 else wall
                box(i*.265*k,s*.675*k,z+.19*k,.197*k,.04*k,.34*k,tint)
                if not distant:
                    box(i*.265*k,s*.7*k,z+.19*k,.017*k,.018*k,.34*k,wall)
            for i in (-1,0,1):
                box(s*.747*k,i*.37*k,z+.19*k,.04*k,.27*k,.34*k,window)
        box(0,0,z+.46*k,1.61*k,1.45*k,.045*k,shadow)
        if not distant:
            box(0,0,z+.26*k,1.52*k,1.45*k,.021*k,wall)
            box(0,0,z+.12*k,1.78*k,1.58*k,.035*k,"BA6655")
            for s in (-1,1):
                for u in (-.83,-.66,.66,.83):
                    box(u*k,s*.77*k,z,.028*k,.024*k,.19*k,shadow)
        # Four sloping sides connect corresponding points on each ring.
        def eave(u, a, height):
            return (a*u*k, -.87*a*k, z+(height+.18*a*u**4)*k)
        for side in range(4):
            def vertex(t, f, h):
                u,v,w = eave(t,f,h)
                if side in (1,3):
                    u,v = -v/.87,u*.87
                return (-u,-v,w) if side>1 else (u,v,w)
            detail = 4 if distant else 8
            for i in range(detail):
                l,r = i*2/detail-1,(i+1)*2/detail-1
                for u,h,v,t,c in ((1.12,.56,1.17,.65,roof),(1.17,.65,1.17,.69,ridge),
                                  (1.17,.69,.71,.81,glaze),(.71,.81,.38,1.10,roof)):
                    mesh.poly([vertex(l,u,h),vertex(r,u,h),vertex(r,v,t),vertex(l,v,t)],c)
        z += 1.10*k
        box(0,0,z-.02,.81*k,.70*k,.05,roof)
    box(0,0,z,.17,.17,.19,ridge)
    box(0,0,z,.047,.047,.53 if tiers>2 else .31,roof)
    c,s = cos(facing),sin(facing)
    mesh.verts[index:] = [(x+scale*(a*c+b*s),y+scale*(b*c-a*s),max(-.22,h*scale-.15))
                          for a,b,h in mesh.verts[index:]]


def _wharf(group, paint):
    mesh = Paint()
    rng = Random(759)
    # Two sweeps of rooflines with independent heights and windows.
    for rank,(r,front,cap,lit) in enumerate(((33,"504E86","43467A","CB9588"),(23,"333867","202F5E","EC9969"))):
        cells = 48 if rank==0 else 32
        for i in range(-cells,cells):
            a = i*1.75/cells
            x,y = r*sin(a),r*cos(a)
            h = .30+rng.uniform(.54,2.1)*(1.+.55*cos(8*a+rank))
            if abs(a+.31)<.14:
                h *= .52
            w = r*1.88/cells
            s,c = sin(a),cos(a)
            def p(u,z,d=0.):
                return x+u*c+s*d, y-u*s+c*d, z
            mesh.poly([p(-.5*w,-.4),p(.5*w,-.4),p(.5*w,h),p(-.5*w,h)], [blend(front,"52719B",.31)]*2+[cap,cap])
            mesh.poly([p(-w*.57,h),p(w*.57,h),p(.36*w,h+.25),p(-.35*w,h+.25)],cap)
            for j in range(int((h-.08)/.45)):
                for k in range(4):
                    if rng.random() < .42:
                        continue
                    u, z = k*w*.234-.414*w,.07+j*.45
                    mesh.poly([p(u,z,-.05),p(u+.11,z,-.05),p(u+.11,z+.14,-.05),p(u,z+.14,-.05)],
                              blend(lit,front,rng.uniform(.24,.78)))
    for a in (-1.42,-.98,-.76,-.51,-.15,.11,.49,.86,1.26,1.59):
        _pavilion(mesh,26*sin(a),26*cos(a),rng.uniform(.95,1.58),rng.choice((2,3,4)),a,True)
    mesh.close("03   Harbour wall",group,paint)
    mesh = Paint()
    for x,y,scale,tiers in ((-17,7,1.27,4),(-13,13,1.12,3),(-9.9,16,1.43,3),(-7.4,16,.79,1),
                            (4.4,17,.82,2),(7.45,16,1.38,5),(10,17,.97,2),(15,9,1.24,3),(18,4,1.6,3)):
        _pavilion(mesh,x,y,scale,tiers,.31*sin(x))
    mesh.close("03   Porcelain rooftops",group,paint)
    _mirror(mesh,group,paint,"Reflected roofs")


def _mirror(src,group,paint,name):
    # Reflected geometry beneath the opaque surface marks gives correct
    # parallax in an orbit, without screen-space reflections or probes.
    mirror = Paint()
    mirror.faces = [face[::-1] for face in src.faces]
    mirror.verts = [(x+.038*sin(17*(z+.22)), y, -.44-z) for x,y,z in src.verts]
    mirror.colors = [blend("245B86",c, .26 if c[0]>.44 else .39) for c in src.colors]
    mirror.close(name,group,paint)


def _bridge(group, paint, lights):
    bridge = Paint()
    # Arch intrados and walking surface have different curvature. Masonry
    # supports meet the water; deck and rail keep a continuous profile.
    for n,(x,r,ht) in enumerate(((-6.56,2.7,.57),(-.3,3.56,.81),(5.96,2.7,.57))):
        def bottom(u):
            return x+r*u,12.,-.22+(ht+.28)*sqrt(max(0.,1.-u*u))
        def deck(u,h):
            return x+r*u,12.,.52+(ht-.11)*(1-u*u)+h
        for i in range(32):
            a,b=i/16-1,(i+1)/16-1
            bridge.poly([bottom(a),bottom(b),deck(b,.0),deck(a,.0)],
                        ["212949","212949","414470","414470"])
            for lo,h,col in ((0.,.08,"1A2949"),(.08,.12,"AD655E"),
                             (.22,.24,"784159"),(.31,.35,"873F54"),(.35,.375,"F49F69")):
                bridge.poly([deck(a,lo),deck(b,lo),deck(b,h),deck(a,h)],col)
            if i%2 == 0:
                bridge.box(*deck(a,.12),.058,.095,.315,"683650","FB995E","313256")
            if i%4 == 0:
                u,v,z = deck(a,.37)
                bridge.box(u,v,z,.081,.082,.074,"E07445","FFE9A1")
        feet = (-1.,1.) if n == 1 else ((-1.,) if n == 0 else (1.,))
        for u in feet:
            foot = x+r*u
            bridge.box(foot,12,-.22,.48,.77,.42,"1F2645","473256")
            bridge.box(foot,12,.20,.34,.53,.87,"34254B","854058")
            bridge.box(foot,12,1.07,.22,.24,.24,"FFC365","753749")
            bridge.box(foot,12,1.31,.32,.31,.084,"3D2954","B96560")
            for off,w in ((.25,.42),(.32,.41),(.83,.37),(1.01,.43)):
                bridge.box(foot,12,off,w,.564,.037,"AA625B","B96560")
            for dx in (-.10,0.,.10):
                bridge.box(foot+dx,11.869,1.07,.015,.018,.24,"764253")
            _halo(lights,foot,11.77,1.19,.83)
    bridge.close("04   Tide crossing",group,paint)
    _mirror(bridge,group,paint,"Reflected arches")


def _ferries(group, paint, lights):
    boats = Paint()
    for side in (-1,1):
        x,y = (6.95,7.65) if side==1 else (-7.62,8.7)
        def p(t,s,h):
            return x+side*t-.19*s,y+s+.19*t,h-.18
        # Slender hull, raised prow, rolled canvas hood and mooring light.
        for i in range(18):
            a,b = i/9-1,(i+1)/9-1
            def hull(q,h):
                return p(1.53*q,-.4*(1.-q*q),.27*q**4+h)
            boats.poly([hull(a,-.04),hull(b,-.04),hull(b,.28),hull(a,.28)],
                       ["161F40","161F40","3A254D","3A254D"])
            boats.poly([hull(a,.245),hull(b,.245),hull(b,.275),hull(a,.275)],"B87053")
            boats.poly([hull(a,.28),hull(b,.28),p(b*1.53,.3,.28+.27*b**4),
                        p(a*1.53,.3,.28+.27*a**4)],"543252")
        for t in (-.59,-.16,.29,.70):
            boats.box(*p(t,-.313,.26),.043,.04,.49,"2B264B")
        for t in (-.35,.49):
            boats.poly([p(t-.16,-.3,.28),p(t+.16,-.3,.28),p(t+.16,-.3,.78),
                        p(t-.16,-.3,.78)],["A5414A","CF6248","81334C","76314C"])
        for i in range(10):
            def hood(t,a):
                return p(t,.47*sin(a),.65+.33*cos(a)+.078*t*t)
            a,b = pi*(i/10-.5),pi*((i+1)/10-.5)
            boats.poly([hood(-.71,a),hood(.80,a),hood(.80,b),hood(-.71,b)],
                       blend("222447","804159",sin(a)**2))
        boats.box(*p(-1.04,0,.28),.028,.037,.62,"2B2346")
        a,b,c = p(-1.04,0,.88)
        boats.box(a,b,c,.11,.14,.16,"FFE584","FF844A")
        _halo(lights,a,b-.09,c+.07,.73)
    boats.close("Moored ferries",group,paint)
    _mirror(boats,group,paint,"Reflected ferries")


def _drift(scene, obj, phase, dx, dz):
    step = max(1,round(scene.render.fps*.58))
    for frame in range(1,scene.frame_end+step,step):
        t = (frame-1)/scene.render.fps
        obj.location = (dx*sin(phase+1.33*t),0,dz*sin(phase+.78*t))
        obj.keyframe_insert(data_path="location", frame=frame, group="River breeze")


def _water(scene, group, paint):
    water = Paint()
    rng = Random(709)
    def stripe(x,y,w,h,z,col):
        water.poly([(x-w,y,z),(x-.31*w,y-h,z),(x+w,y,z),(x+.28*w,y+h,z)],col)
    rows = ((-17,"18335D"),(3,"24577F"),(5.5,"23799C"),(10,"3386AD"),
            (15,"386899"),(19,"354776"),(35,"3B3871"))
    for (l,a),(r,b) in zip(rows,rows[1:]):
        water.poly([(-90,l*6,-7.),(90,l*6,-7.),(90,r*6,-7.),(-90,r*6,-7.)], [a,a,b,b])
    for j in range(100):
        a,b = (j-50)*.034,(j-49)*.034
        water.poly([(21.75*sin(a),21.75*cos(a),-6.),(21.75*sin(b),21.75*cos(b),-6.),
                    (21.75*sin(b),21.75*cos(b),-.203),(21.75*sin(a),21.75*cos(a),-.203)],
                   ["2177A4","2177A4","40557F","40557F"])
    for i in range(1750):
        x,y = rng.uniform(-16,16),rng.uniform(2.4,20.84)
        stripe(x,y,rng.uniform(.07,.65),rng.uniform(.027,.077),-.217+i*.000002,
               blend("163B75","58C2D7",rng.random()**2*.65))
    for x in (-13,-9.9,-7.4,-3.86,3.26,4.4,7.45,10.,15):
        for j in range(46):
            y = rng.uniform(4.,11.9) if abs(x)<4 else rng.uniform(6.5,16)
            stripe(x*(y+5)/(17 if abs(x)<4 else 21)+rng.gauss(0,.21),y,rng.uniform(.02,.22),
                   rng.uniform(.013,.07),-.213+j*.000016,blend("6D5679","FFB861",rng.random()**2))
    water.close("05   Blue glass",group,paint)
    for side in range(2):
        water = Paint()
        for i in range(165):
            y = rng.uniform(2.85,17.3)
            dx = rng.gauss(0,(y+6)*.054)
            c = exp(-abs(dx)*1.34-abs(y-6.4)*.149)*rng.uniform(.38,1.)
            stripe(-.31*(y+4.8)+dx,y,rng.uniform(.061,.56),rng.uniform(.018,.08),
                   -.211+side*.004+i*.000014,blend("3688B9","D9FAFF",c))
        for i in range(95):
            x,y = rng.uniform(-14,14),rng.uniform(2.7,14.3)
            stripe(x,y,rng.uniform(.07,.34),.024,-.203+side*.003+i*.000017, "67C3D7")
        streaks = water.close("06   Ripple %d" % (side+1),group,paint)
        _drift(scene,streaks,side*pi,.091,0)


def _pier(group):
    floor = Paint()
    rng = Random(171)
    # A flush stone surface across the whole action area. Baked pools of
    # colour join the edge lamps to the pavement. Contact shadows stay live.
    floor.box(0,-4.5,-.6,22.,14.7,.596,"27283F","26334D")
    def stone(x,y,mix):
        col = blend("32416B","4D5B80",mix)
        col = blend(col,"70ACCA",.58*exp(-.21*x*x-.18*(y-1.2)**2))
        return blend(col,"FF8E55",.63*exp(-.74*(abs(x)-3.2)**2-.64*(y-2.8)**2))
    for i in range(-16,4):
        y = .68*i
        for j in range(-9,9):
            x = 1.22*j+.61*(i%2)
            t = rng.uniform(.07,.51)
            corners = [(x,y,0),(x+1.206,y,0),(x+1.206,y+.671,0),(x,y+.671,0)]
            floor.poly(corners,[stone(u,v,t) for u,v,_ in corners])
            floor.poly([(x,y,.0001),(x+1.206,y,.0001),(x+1.206,y+.012,.0001),
                        (x+.04,y+.012,.0001)],"6C7991")
    floor.box(0,2.777,-.012,22.,.139,.022,"5A617E","8AA2AF")
    for i in (-1.,1.):
        floor.box(0,2.777+i*.033,.01,22.,.013,.001,"CA915F")
    # Compass rings are subtle enough to keep the soles and shadows clear.
    for r,w,col in ((1.74,.015,"A68D80"),(1.84,.008,"B9B0A3"),(2.16,.013,"6C7A8F")):
        _ring(floor,r,r+w,.001,col)
    for i in range(12):
        a = tau*i/12
        def p(u,r):
            return u*cos(a)+r*sin(a),-u*sin(a)+r*cos(a),.0015
        floor.poly([p(-.059,1.795),p(0,1.765),p(.059,1.795),p(0,1.837)],"DCA96F")
        # Brass hooks leave the inlay open toward the action.
        for side in (-1.,1.):
            path = [(.039,1.865),(.104,1.914),(.191,1.861),(.333,1.86),(.405,1.89)]
            for (u,r),(v,s) in zip(path,path[1:]):
                floor.poly([p(side*u,r),p(side*v,s),p(side*v,s+.013),p(side*u,r+.013)],
                           "85829B")
        if i%3==0:
            for side in (-1.,1.):
                floor.poly([p(0,1.92),p(side*.14,2.006),p(0,2.22),p(side*.104,2.007)],
                           "DBA568")
    floor.close("07   Tide dial",group,_paint("Blue stone / live shadows",True))


def _silk(mesh, halo, x, y, z, width, floating=False):
    # A faceted lacquered paper shade with amber ribs and a silk tassel.
    def point(r,a,h):
        return (x+width*r*sin(a),y+width*r*cos(a),z+width*h)
    profile = ((-.79,.31,"991F3B"),(-.65,.42,"F44729"),(-.38,.55,"FFA13C"),
               (.11,.59,"FFE887"),(.42,.52,"FF9635"),(.62,.39,"F34825"),(.69,.28,"AB2835"))
    if floating:
        profile = ((-.61,.35,"FFD560"),(-.34,.49,"FFB842"),(.31,.56,"F36836"),(.57,.46,"ED453E"))
    count = 8 if floating else 16
    for i in range(count):
        a,b = i*tau/count,(i+1)*tau/count
        for (h,r,c),(g,s,d) in zip(profile,profile[1:]):
            mesh.poly([point(r,a,h),point(r,b,h),point(s,b,g),point(s,a,g)], [c,c,d,d])
            if not floating:
                mesh.poly([point(r+.005,a,h),point(r+.005,a+.03,h),
                           point(s+.005,a+.03,g),point(s+.005,a,g)],"D85A32")
    w = width
    if not floating:
        for offset in (-.83,.66):
            mesh.box(x,y,z+w*offset,.61*w,.59*w,.14*w,"62243C","F8BD6A","462143")
        mesh.box(x,y,z-w*1.08,.045*w,.05*w,w*.25,"FFB248")
        mesh.box(x,y,z-w*1.48,.111*w,.105*w,w*.43,"F04531","FFCA6F","AC2236")
    _halo(halo,x,y-w*.65,z,w*1.74)


def _backlight(mesh, name, group, additive, y):
    # EEVEE sorts blended objects by origin. Put each glow behind the
    # performers rather than at the shared origin of our batched meshes.
    mesh.verts = [(u,v-y,h) for u,v,h in mesh.verts]
    obj = mesh.close(name,group,additive)
    obj.location.y = y
    return obj


def _lights(scene, group, paint, additive):
    lamps, halo = Paint(), Paint()
    for side in (-1.,1.):
        # Lantern arms on the quay bracket the action; the central bay
        # and the whole camera side of the pier are free of uprights.
        for i in range(3):
            x, y = side*(4.12+2.87*i),2.67
            for z,w,h,col in ((0.,.27,.28,"27334D"),(.28,.32,.084,"82616D"),
                              (.364,.107,2.31,"4C2B4E"),(2.59,.16,.16,"CD7C53"),
                              (2.78,.25,.062,"272849")):
                lamps.box(x,y,z,w,w,h,col,"EEAA65","2C2A4B")
            lamps.box(x-side*.341,y,2.49,1.36,.097,.077,"B9583F","FFBE5D","403054")
            lamps.box(x-side*.8,y,2.19,.018,.018,.31,"BA654C")
            lamps.poly([(x,y-.057,2.15),(x,y-.057,2.31),(x-side*.44,y-.057,2.51),
                        (x-side*.54,y-.057,2.5)],"BA6646")
            _silk(lamps,halo,x-side*.80,y,1.91,.37)
            _silk(lamps,halo,x+side*.28,y,2.22,.234)
            lamps.box(x+side*.28,y,2.35,.014,.018,.14,"BA654C")
            for h,w in ((.36,.22),(.47,.142),(.52,.142),(2.36,.127),(2.44,.16),(2.74,.202)):
                lamps.box(x,y,h,w,w,.029,"C37949","F9BF62","733D54")
            for h, width in ((2.76,.45),(2.83,.32),(2.91,.16),(2.98,.063)):
                lamps.box(x,y,h,width,width*.87,.074,"392448","CE7953","2C274A")
            for dx in (-.96,-.899,-.85,.098,.18):
                lamps.box(x+side*dx,y,2.473,.028,.126,.106,"F69556","FFCE6C","BA5340")
            lamps.poly([(x-.079,y-.11,2.536),(x,y-.11,2.627),(x+.079,y-.11,2.536),
                        (x,y-.11,2.44)],"FFCC63")
            # Distant pools of warm light below the edge.
            for n in range(4):
                u = x-side*.80+side*n*.132
                lamps.box(u,y+.215,.031,.069,.04,.025,"FFB95B")
    lamps.close("08   Ferry lanterns",group,paint)
    _backlight(halo,"09   Apricot light",group,additive,2.4)
    rng = Random(498)
    for i in range(3):
        lamps,halo = Paint(),Paint()
        for j in range(11):
            a = rng.uniform(-1.39,1.39)
            d = rng.uniform(9.,32.)
            z = rng.uniform(.14,.34)*d
            if -.44<a<-.23 and z/d<.195:
                continue
            _silk(lamps,halo,d*sin(a),d*cos(a),z,rng.uniform(.083,.24),True)
        shades = lamps.close("10   Wishes %d" % (i+1),group,paint)
        radiant = _backlight(halo,"11   Radiance %d" % (i+1),group,additive,13.)
        radiant.parent = shades
        _drift(scene,shades,i*2.11,.109,.21)


def lantern_port(scene):
    group = collection("Stage   /   Lantern port")
    _lighting(scene,group,False)
    for lamp in group.objects:
        if lamp.data.type == "SUN":
            lamp.data.color = (.81,.87,1.)
            lamp.data.energy = 2.67
        elif lamp.location.y>0:
            lamp.data.color = (1.,.51,.24)
            lamp.data.energy = 231
    sky = scene.world.node_tree.nodes.get("Background")
    sky.inputs[0].default_value = (.28,.36,.63,1.)
    paint = _paint("Midnight enamel",False)
    lights = Paint()
    _sky(group,paint)
    _wharf(group,paint)
    _bridge(group,paint,lights)
    _ferries(group,paint,lights)
    _water(scene,group,paint)
    _pier(group)
    additive = _light_paint()
    _backlight(lights,"Bridge lights",group,additive,9.)
    _lights(scene,group,paint,additive)
