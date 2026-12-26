#include "fight_canvas.h"

#include <QKeyEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QVector3D>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace {
const QColor aqua(0x50e6cd), orange(0xff996f);
QVector3D vec(const QJsonValue& data)
{
    const auto a = data.toArray();
    return QVector3D(float(a.at(0).toDouble()), float(a.at(1).toDouble()), float(a.at(2).toDouble()));
}

struct Projection {
    QVector3D eye, right, up, forward;
    QSizeF size;
    double span, lens;

    Projection(const QJsonObject& camera, QSizeF box, bool plan) : eye(vec(camera["eye"])), size(box),
        span(camera["ortho"].toDouble()), lens(camera["lens"].toDouble())
    {
        if (plan) {
            const auto center = vec(camera["focus"]);
            eye = {center.x(), center.y(), 8.f};
            right = {1.f,0,0};
            up = {0,1.f,0};
            forward = {0,0,-1.f};
            span = qMax(4., span * 1.12);
            return;
        }
        const auto angles = vec(camera["angles"]);
        const double a = qDegreesToRadians(angles.x()), p = qDegreesToRadians(angles.y());
        const double r = qDegreesToRadians(angles.z());
        const QVector3D x(float(cos(a)),float(-sin(a)),0.f);
        const QVector3D y(float(sin(a)*sin(p)),float(cos(a)*sin(p)),float(cos(p)));
        right = x*float(cos(r)) + y*float(sin(r));
        up = y*float(cos(r)) - x*float(sin(r));
        forward = {float(sin(a)*cos(p)),float(cos(a)*cos(p)),float(-sin(p))};
    }

    double depth(QVector3D v) const { return QVector3D::dotProduct(v-eye,forward); }
    double scale(QVector3D v) const { return size.width() / (span>0. ? span : 36.*qMax(.15,depth(v))/qMax(lens,1.)); }
    QPointF map(QVector3D v) const
    {
        const auto d = v-eye;
        const auto s = scale(v);
        return {.5*size.width()+QVector3D::dotProduct(d,right)*s,
                .5*size.height()-QVector3D::dotProduct(d,up)*s};
    }
};

struct Form {
    double depth;
    QPointF a,b;
    double radius;
    QColor ink;
    bool face;
};

// Same strict threshold as combat_camera.confirmed_impact. Missing or stale
// rig samples must never upgrade a miss to a connection.
bool connected(const QJsonObject& mark, const QJsonArray& drift, int count)
{
    const int at = mark["frame"].toInt(-1);
    const auto response = mark["response"].toString();
    const double error = mark["error_mm"].toDouble(-1.);
    const auto actual = mark["actual"].toArray();
    const int actor = mark["actor"].toInt(-1);
    if (at < 0 || at >= count || actor < 0 || actor > 1 || (response != "hit" && response != "block")
            || mark.contains("hit_body_gap_mm") || actual.size() != 3 || error < 0.) return false;
    for (const auto& value : actual) if (!value.isDouble()) return false;
    const double offset = drift.isEmpty() ? 0. : drift.size()==count ? drift.at(at).toDouble(-1.) : -1.;
    return offset >= 0. && offset < 12.-error;
}

QPointF unit(QPointF v, QPointF fallback = {})
{
    const double length = std::hypot(v.x(), v.y());
    return length > 1.e-5 ? v/length : fallback;
}

// Draw all pressure marks behind the posing guides. The center, contact
// ring, planted feet and silhouette stay readable even in a close shot.
void drawImpact(QPainter& p, const Projection& camera, const QJsonArray& poses,
                const QJsonObject& mark, int frame, int fps, double amount, bool strong,
                const QString& style, double t)
{
    const int n = mark["frame"].toInt(), actor = mark["actor"].toInt();
    const auto move = mark["move"].toString();
    const bool blade = move == "slash", block = mark["response"] == "block";
    const bool leg = move.contains("kick"), surge = style == "surge";
    const auto hit = vec(mark["actual"]);
    if (camera.depth(hit) <= .15) return;
    const auto center = camera.map(hit);
    const double pixels = camera.scale(hit), width = camera.size.width();
    const double release = 1.-(1.-t)*(1.-t), fade = std::pow(1.-t, 1.3);
    const QColor glow(blade ? 0xff8a32 : actor ? 0xff642e : 0x00c9dd);
    const QColor core(blade ? 0xfff7cc : actor ? 0xfff2ad : 0xdeffee);
    const QColor rim(blade ? 0x60172d : actor ? 0x2d1233 : 0x081d3b);
    // A long stroke passing behind an unrelated face can look like a
    // second connection. End it before that silhouette, even on a hold.
    const auto pair = poses.at(n).toArray();
    const auto present = poses.at(frame).toArray();
    const auto head = [&](int i) { return vec(present.at(i).toObject()["head"]); };
    const QVector3D heads[] = {head(0),head(1)};
    auto nib = [&](QPointF a, QPointF b, double radius) {
        const auto v = unit(b-a);
        for (const auto& h : heads) {
            const auto delta = camera.map(h)-a;
            const double gap = qMin(camera.scale(h)*.134,.12*camera.size.height())+radius;
            const double along = QPointF::dotProduct(delta,v);
            const double across = delta.x()*v.y()-delta.y()*v.x();
            if (along <= 0. || std::abs(across) >= gap || QLineF(camera.map(h),center).length() <= gap) continue;
            const double edge = along-std::sqrt(gap*gap-across*across);
            if (edge <= 0.) return;
            if (edge < QPointF::dotProduct(b-a,v)) b = a+v*edge;
        }
        const auto axis = b-a;
        const auto side = unit({axis.y(), -axis.x()})*radius;
        const auto shoulder = a+axis*.22;
        p.setPen(Qt::NoPen);
        p.setBrush(rim);
        p.drawConvexPolygon(QPolygonF{a, shoulder+side*1.28, b, shoulder-side*1.1});
        p.setBrush(glow);
        p.drawConvexPolygon(QPolygonF{a, shoulder+side, b, shoulder-side*.74});
        p.setBrush(core);
        p.drawConvexPolygon(QPolygonF{a, shoulder+side*.51, a+axis*.81, shoulder-side*.2});
    };
    p.setOpacity(qMin(1., amount*1.45)*std::pow(1.-t, .42));
    if (style == "classic") {
        const double scale = pixels*amount*(blade ? 1. : block ? .546 : .78);
        // A subtle glint can fit entirely behind a glove or the 14 px
        // contact guide. Offset short rays while preserving travel and fade.
        const double pad = qMax(0., qMax(15.,pixels*.12)-scale*.24);
        for (int i=0; i<10; ++i) {
            const double wobble = std::sin(n*13.+actor+i*7.);
            const double a = i*.628319+.21+.096*wobble;
            const QPointF v(std::cos(a),-std::sin(a));
            const double reach = scale*(.286+.054*wobble+t*.52)*(i%2 ? .75 : 1.);
            const double tail = qMax(0., reach - scale*(.318+.039*wobble)*std::pow(1.-t,1.8));
            const auto drop = QPointF(0.,pixels*.10*t*t);
            nib(center+v*(tail+pad)+drop, center+v*(reach+pad)+drop, scale*fade*(i%2 ? .015 : .029));
        }
        return;
    }

    const auto rig = pair.at(actor).toObject();
    const auto suffix = "."+mark["side"].toString();
    const auto root = leg ? QStringLiteral("pelvis") : "shoulder"+suffix;
    const auto tip = blade ? QStringLiteral("tip") : (leg ? "toe" : "hand")+suffix;
    // Flatten along the ray through the actual contact, matching the baked
    // brush plane even when the mark is off axis in a perspective shot.
    const auto front = (hit-camera.eye)/float(camera.depth(hit));
    auto flat = [&](QVector3D v) {
        v -= front*QVector3D::dotProduct(v,camera.forward);
        return QPointF(QVector3D::dotProduct(v,camera.right), -QVector3D::dotProduct(v,camera.up));
    };
    auto d = flat(hit-vec(rig[root]));
    d = std::hypot(d.x(),d.y()) > .025 ? unit(d) : QPointF(1-2*actor,0.);
    const int earlier = qMax(0,n-int(std::nearbyint(fps*.075)));
    const auto previous = poses.at(earlier).toArray().at(actor).toObject();
    const auto speed = flat(vec(rig[tip])-vec(previous[tip]));
    if (std::hypot(speed.x(),speed.y()) > .045 && QPointF::dotProduct(speed,d) >= 0.)
        d = unit(d+unit(speed)*.67);
    const auto up = QPointF(d.y(),-d.x())*(1-2*actor);
    const double size = qMin(.29*width,pixels*qMin(1.30,amount));
    auto ray = [&](QPointF axis, double reach, double weight) {
        const auto v = unit(axis);
        const auto a = center+v*((blade ? .027 : .058)*pixels+size*reach*.88*release);
        nib(a,a+v*(size*reach*fade),size*weight*fade);
    };
    const double scale = surge ? width*.164*qMin(1.22,std::pow(amount,.72))*(strong || blade ? 1. : .78)
                               : size*.47;
    const double extent = scale*std::pow(1.-t,1.17);
    if (blade) {
        for (int i=0; i<2; ++i) {
            if (!block && i!=actor) continue;
            const auto a = pair.at(i).toObject();
            const auto edge = unit(flat(vec(a["tip"])-vec(a["grip"])),up);
            ray(edge,.51,.040);
            ray(-edge,.33,.029);
            if (surge) for (int sign : {-1,1}) {
                const auto start = center+edge*(sign*scale*(.05+.74*release));
                nib(start,start+edge*(sign*extent*1.24),extent*.064);
            }
        }
    } else if (block) {
        ray(up-d*.54,.31,.024);
        ray(-up-d*.81,.43,.032);
        ray(up+d*.11,.22,.016);
        ray(-up+d*.24,.22,.019);
    } else {
        ray(d+up*.37,.51,.045);
        ray(d-up*.72,.41,.025);
        ray(-d+up*.84,.34,.029);
        ray(-d-up*.36,.39,.027);
    }
    const int fragments = blade ? 13 : strong ? 9 : 5;
    for (int i=0; i<fragments; ++i) {
        const double seed = std::sin(n*.29+i*1.73);
        const double angle = (i+.47+seed*.24)*6.283185/fragments;
        const auto axis = d*std::cos(angle)+up*std::sin(angle);
        const auto a = center+size*(axis*((.21+.47*release)*(1.+.3*seed))+QPointF(0.,.21*t*t));
        nib(a,a+axis*size*fade*(.063+.029*seed),size*fade*.013);
    }
    if (!surge && !strong) return;
    if (!surge && !blade && !block) {
        for (double angle : {-.23,-.05,.18}) {
            const auto v = d*std::cos(angle)+up*std::sin(angle);
            const auto start = center+v*size*(.14+.68*release);
            nib(start,start+v*size*fade*.86,fade*size*.023);
        }
    }
    if (surge) {
        for (int sign : {-1,1}) {
            if (block && !blade) {
                const auto axis = unit(up*sign-d*(.73+.31*sign));
                const auto start = center+axis*scale*(.14+.44*release);
                nib(start,start+axis*(extent*1.52),extent*.079);
            }
            // Short edge strokes converge on the projected contact.
            for (double angle : {-.45,.17,.74}) {
                const auto v = d*(sign*std::cos(angle))+up*std::sin(angle);
                const auto bound = [](double x, double dx, double span) {
                    return std::abs(dx) < .0001 ? span*100. : ((dx>0. ? span : 0.)-x)/dx;
                };
                const auto limit = qMin(bound(center.x(),v.x(),width),
                                        bound(center.y(),v.y(),camera.size.height()));
                const auto reach = qMin(limit*.32,scale*.88)*fade*fade;
                const auto edge = center+v*(limit+3.);
                if (edge.y() < 24. && (edge.x() < 112. || edge.x() > width-64.)) continue;
                if (reach > 2.) nib(edge,center+v*(limit-reach),reach*.037);
            }
        }
        if (!block && !blade) for (double angle : {-.57,-.14,.21,.55}) {
            const auto v = d*std::cos(angle)+up*std::sin(angle);
            const auto start = center+v*scale*(.21+.72*release);
            nib(start,start+v*extent*(1.86-std::abs(angle)),.083*extent);
        }
    }
    // Two tapered crescents leave a gap along the line of the strike.
    for (int sign : {-1,1}) {
        const auto along = blade ? d*sign : block ? -d : d;
        const auto lead = center+along*(scale*(.50+.68*release));
        const auto bend = up*(sign*scale*((blade ? .58 : .81)+.47*release));
        const auto end = center+bend-d*scale*.15;
        QPainterPath arc(lead);
        arc.quadTo(lead+bend*.92,end);
        arc.quadTo(lead+bend*(.92-.15*fade)-along*(extent*.17),lead);
        p.fillPath(arc,glow);
    }
}

// Only mark a measured air-to-ground change. A pose under review can have
// an airborne boot, missing support data or a later rig correction.
void drawLanding(QPainter& p, const Projection& camera, const QJsonArray& poses,
                 int actor, int touch, double amount, double t, bool surge)
{
    const auto body = poses.at(touch).toArray().at(actor).toObject();
    const auto previous = poses.at(touch-1).toArray().at(actor).toObject();
    QVector3D anchor(0,0,10);
    for (const auto& foot : {"heel.L","toe.L","heel.R","toe.R"}) {
        if (body[foot].toArray().size()!=3 || vec(previous[foot]).z() <= .035f) return;
        const auto pos = vec(body[foot]);
        if (pos.z() < anchor.z()) anchor = pos;
    }
    if (anchor.z() < .031f || anchor.z() > .035f || camera.depth(anchor) <= .15) return;
    anchor.setZ(.009f);
    const double fade = std::pow(1.-t,1.18);
    const auto x = QVector3D(camera.right.x(),camera.right.y(),0).normalized();
    const auto y = QVector3D(-x.y(),x.x(),0);
    const double radius = (.15+.43*t*(2.-t))*qMin(amount,1.25);
    p.setOpacity(qMin(1.,amount*1.5)*fade);
    const double weight = qBound(.8,camera.scale(anchor)*.023*amount,4.);
    p.setPen(QPen(QColor(0xffdf9d),weight,Qt::SolidLine,Qt::RoundCap));
    for (int part=0; part<4; ++part) {
        QPolygonF arc;
        for (int i=0; i<=8; ++i) {
            const double a = part*1.57+.13+i*.148;
            arc << camera.map(anchor+x*float(radius*std::cos(a))+y*float(.8*radius*std::sin(a)));
        }
        p.drawPolyline(arc);
    }
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0xffb462));
    for (int sign : {-1,1}) for (int i=0; i<3; ++i) {
        const auto root = camera.map(anchor+x*float(sign*radius*(.19+.31*i)));
        const auto span = camera.scale(anchor)*fade*amount*(surge ? .31 : .16);
        const auto end = root+QPointF(sign*span*(1.+.28*i),-span*(1.-.29*i));
        p.drawConvexPolygon(QPolygonF{root,root+QPointF(sign*weight,-weight*2.),end});
    }
}
}

FightCanvas::FightCanvas(QWidget* parent) : QWidget(parent)
{
    setObjectName("fightCanvas");
    setMinimumSize(258,140);
    setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
}

void FightCanvas::setMotion(const QJsonObject& solution)
{
    poses = solution.value("frames").toArray();
    const auto framing = solution.value("framing").toObject();
    cameras = framing["cameras"].toArray();
    fixed = framing["fixed"].toObject();
    shots = framing["shots"].toArray();
    const auto report = solution["report"].toObject();
    contacts = report["contacts"].toArray();
    rigDrift = report["cast"].toObject()["contact_drift_mm"].toArray();
    hint.clear();
    update();
}

void FightCanvas::setAccents(const QJsonObject& plan, const QJsonObject& settings)
{
    accentFps = plan["fps"].toInt();
    accentBeats = plan["beats"].toArray();
    impactStyle = settings["impactStyle"].toString("classic");
    accentLevel = settings["view"].toString("director") == "director" ?
                  settings["accents"].toDouble(1.) : 0.;
    update();
}

void FightCanvas::setRigDrift(const QJsonArray& mm)
{
    rigDrift = mm;
    update();
}

QJsonArray FightCanvas::timelineBeats() const
{
    // Match the same events as the live and rendered accents. Keep a
    // review note at a missed mark without triggering a timeline effect.
    QJsonArray out;
    for (const auto& item : accentBeats) {
        auto beat = item.toObject();
        if (beat["response"] == "hit" || beat["response"] == "block") {
            bool verified = false;
            for (const auto& v : contacts) {
                const auto mark = v.toObject();
                if (mark["frame"] != beat["frame"]) continue;
                verified = mark["actor"] == beat["actor"] && mark["response"] == beat["response"]
                    && mark["move"] == beat["move"] && mark["side"].toString() == beat["side"].toString("R")
                    && connected(mark,rigDrift,int(poses.size()));
                break;
            }
            if (!verified) beat["response"] = "check reach";
        }
        out.append(beat);
    }
    return out;
}

void FightCanvas::clear(const QString& message)
{
    poses = {}; cameras = {}; contacts = {}; shots = {}; rigDrift = {}; fixed = {};
    hint = message;
    update();
}

void FightCanvas::setFrame(int i) { frame = i; update(); }
void FightCanvas::setView(int v) { view = v; update(); }
void FightCanvas::setTrails(bool on) { trails = on; update(); }

void FightCanvas::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(),QColor(0x0d1016));
    if (frame < 0 || frame >= poses.size() || frame >= cameras.size()) {
        p.setPen(QColor(0xaab9c8));
        p.drawText(rect().adjusted(24,12,-24,-12),Qt::AlignCenter|Qt::TextWordWrap,hint);
        return;
    }
    QSizeF bounds(16.,9.);
    bounds.scale(size(),Qt::KeepAspectRatio);
    const QRectF box({0,0},bounds);
    p.translate((width()-bounds.width())*.5,(height()-bounds.height())*.5);
    p.setClipRect(box);
    QLinearGradient bg(box.topLeft(),box.bottomLeft());
    bg.setColorAt(0,QColor(0x1b2431)); bg.setColorAt(1,QColor(0x111820));
    p.fillRect(box,bg);
    Projection camera(view ? fixed : cameras.at(frame).toObject(),bounds,view==2);
    // The same pinhole and orthographic projections as the saved cameras.
    for (int row = -16; row <= 16; ++row) {
        p.setPen(QPen(QColor(166,202,224,row==0?45:20),1.));
        const auto grid = [&](QVector3D a, QVector3D b) {
            const auto za = camera.depth(a), zb = camera.depth(b);
            if (za <= .3 && zb <= .3) return;
            if (za <= .3) a += (b-a)*float((.3-za)/(zb-za));
            if (zb <= .3) b += (a-b)*float((.3-zb)/(camera.depth(a)-zb));
            p.drawLine(camera.map(a),camera.map(b));
        };
        grid({-.5f*16,row*.5f,0.f},{.5f*16,row*.5f,0.f});
        grid({row*.5f,-8.f,0.f},{row*.5f,8.f,0.f});
    }
    // Contact feedback only in the shot camera. Use the artist's exact
    // durations and half-open cut boundaries from combat_accents.py.
    if (!view && camera.span == 0. && accentLevel > 0. && accentLevel <= 1.5
            && (accentFps == 24 || accentFps == 30 || accentFps == 60)
            && (impactStyle == "ink" || impactStyle == "surge" || impactStyle == "classic")) {
        for (int i=int(contacts.size())-1; i>=0; --i) {
            const auto mark = contacts.at(i).toObject();
            const int n = mark["frame"].toInt(-1);
            if (n > frame) continue;
            if (!connected(mark,rigDrift,int(poses.size()))) break;
            bool inShot = false;
            for (const auto& item : std::as_const(shots)) {
                const auto shot = item.toObject();
                if (shot["first"].toInt() <= n && frame < shot["end"].toInt()) {
                    inShot = shot["kind"].toString() != "locked";
                    break;
                }
            }
            if (!inShot) break;
            double power = 0.;
            for (const auto& item : std::as_const(accentBeats)) {
                const auto beat = item.toObject();
                if (beat["frame"].toInt(-1) == n && beat["actor"] == mark["actor"]
                        && beat["move"] == mark["move"] && beat["response"] == mark["response"]
                        && beat["side"].toString("R") == mark["side"].toString()) {
                    power = beat["power"].toDouble(1.);
                    break;
                }
            }
            if (power < .5 || power > 1.5) break;
            const auto move = mark["move"].toString();
            const bool strong = power >= (move.contains("kick") ? .90 : 1.05);
            const bool blade = move == "slash";
            const double duration = (strong || blade ? .211 : .145)+(impactStyle == "surge" ? .042 : 0.);
            int length = qMax(3,qRound(accentFps*duration));
            if (impactStyle == "classic") length = qRound(accentFps*(blade ? .17 : .137));
            else if (i+1 < contacts.size()) length = qMin(length,contacts.at(i+1).toObject()["frame"].toInt()-n);
            const int touch = mark["landing"].toInt(-1);
            const int echoFrames = qMax(3,qRound(.24*accentFps));
            const bool echo = move == "air_kick" && strong && impactStyle != "classic"
                    && touch > n && frame >= touch && frame < touch+echoFrames;
            if (frame < n+length || echo) {
                p.save();
                p.setClipRegion(QRegion(box.toRect())-QRect(0,0,112,24)-QRect(int(box.width())-64,0,64,24));
                if (frame < n+length)
                    drawImpact(p,camera,poses,mark,frame,accentFps,accentLevel*power,
                               strong,impactStyle,(frame-n)/double(length));
                if (echo) {
                    const double offset = rigDrift.isEmpty() ? 0. : rigDrift.at(touch).toDouble(-1.);
                    if (offset >= 0. && offset < 12.)
                        drawLanding(p,camera,poses,mark["actor"].toInt(),touch,accentLevel*power,
                                    (frame-touch)/double(echoFrames),impactStyle == "surge");
                }
                p.restore();
            }
            break;
        }
    }
    const auto pair = poses.at(frame).toArray();
    QList<Form> shapes;
    for (int actor=0; actor<2; ++actor) {
        const auto rig = pair.at(actor).toObject();
        const auto ink = actor ? orange : aqua;
        const auto v = [&](const QString& k) { return vec(rig[k]); };
        const auto bone = [&](QString a, QString b, double r, QColor c, bool face=false) {
            const auto a3 = v(a), b3=v(b);
            const auto mid = (a3+b3)*.5f;
            shapes.append({camera.depth(mid),camera.map(a3),camera.map(b3),
                           qBound(1.25, camera.scale(mid)*r, .095*bounds.height()), c,face});
        };
        const auto core = ink.darker(157);
        bone("pelvis","spine",.112,core);
        bone("spine","chest",.13,core);
        bone("chest","neck",.051,ink);
        bone("neck","head",.044,core);
        bone("head","nose",.099,ink,true);
        for (const auto& side : {QStringLiteral(".L"),QStringLiteral(".R")}) {
            const auto front = camera.depth(v("shoulder"+side)) < camera.depth(v("chest"));
            const auto shade = front ? ink : ink.darker(142);
            bone("pelvis","hip"+side,.072,core);
            bone("chest","shoulder"+side,.06,core);
            bone("shoulder"+side,"elbow"+side,.045,shade);
            bone("elbow"+side,"wrist"+side,.035,shade);
            bone("wrist"+side,"hand"+side,.046,shade.lighter(122));
            bone("hip"+side,"knee"+side,.06,shade);
            bone("knee"+side,"ankle"+side,.042,shade);
            bone("ankle"+side,"heel"+side,.038,core);
            bone("heel"+side,"toe"+side,.037,shade);
            for (const auto& foot : {"heel","toe"}) {
                auto q = v(foot+side);
                const auto contact = q.z() <= .043;
                q.setZ(0);
                p.setBrush(QColor(0,0,0,78));
                p.setPen(Qt::NoPen);
                p.drawEllipse(camera.map(q),camera.scale(q)*.1,camera.scale(q)*.028);
                if (contact) {
                    p.setPen(QPen(ink,1.45));
                    p.setBrush(Qt::NoBrush);
                    p.drawEllipse(camera.map(q),camera.scale(q)*.06,qMax(2.,camera.scale(q)*.015));
                }
            }
        }
        if (rig.contains("tip")) bone("grip","tip",.012,QColor(0xfff4c7));
        if (trails) {
            const QStringList points = rig.contains("tip") ? QStringList{"tip"} :
                                                            QStringList{"hand.L","hand.R","toe.L","toe.R"};
            for (const auto& key : points) {
                auto prev = camera.map(v(key));
                for (int j=1; j<=qMin(frame,8); ++j) {
                    const auto point = camera.map(vec(poses.at(frame-j).toArray().at(actor).toObject()[key]));
                    auto trail = ink;
                    trail.setAlpha(205-23*j);
                    p.setPen(QPen(trail,2.5-j*.21,Qt::SolidLine,Qt::RoundCap));
                    p.drawLine(prev,point);
                    prev = point;
                }
            }
        }
    }
    std::stable_sort(shapes.begin(),shapes.end(),[](const Form& l,const Form& r){ return l.depth>r.depth; });
    for (const auto& piece : std::as_const(shapes)) {
        const auto line = [&](QColor c,double r) {
            p.setPen(QPen(c,r*2,Qt::SolidLine,Qt::RoundCap));
            if (piece.face || piece.a == piece.b) {
                p.setPen(Qt::NoPen);
                p.setBrush(c);
                p.drawEllipse(piece.a,r,r);
            } else p.drawLine(piece.a,piece.b);
        };
        line(QColor(0x111b23),piece.radius+1.);
        line(piece.ink,piece.radius);
        if (piece.face) {
            p.setBrush(QColor(0x182331));
            auto point = .70*piece.b + .30*piece.a;
            p.drawEllipse(point,piece.radius*.31,piece.radius*.24);
        } else {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(250,253,255,69));
            p.drawEllipse(piece.a,piece.radius*.61,piece.radius*.61);
        }
    }
    for (const auto& v: contacts) {
        const auto contact = v.toObject();
        if (contact["frame"].toInt() != frame) continue;
        const auto pos = camera.map(vec(contact["actual"]));
        const bool dodge = !connected(contact,rigDrift,int(poses.size()));
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(0xffd480),2.,dodge?Qt::DashLine:Qt::SolidLine));
        p.drawEllipse(pos,14.,14.);
        if (!dodge) p.drawEllipse(pos,4.,4.);
    }
    p.setPen(QColor(0x9eafbe));
    auto font = p.font();
    font.setPixelSize(11);
    font.setWeight(QFont::DemiBold);
    p.setFont(font);
    p.drawText(box.adjusted(12,9,-12,-10),Qt::AlignLeft|Qt::AlignTop, tr("POSE PREVIEW"));
    p.drawText(box.adjusted(12,9,-12,-10),Qt::AlignRight|Qt::AlignTop,QString("F %1").arg(frame,3,10,QChar('0')));
}

namespace {
constexpr int laneStart = 75;
constexpr int rightSpace = 16;
}

FightStrip::FightStrip(QWidget* parent) : QWidget(parent)
{
    setObjectName("fightBeats");
    setAccessibleName(tr("Contact timeline"));
    setToolTip(tr("Click to seek. Drag a diamond to retime. Ctrl+wheel to zoom. Shift+wheel to pan."));
    setFixedHeight(98);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
}

void FightStrip::setPlan(const QJsonObject& plan,int index)
{
    const auto frames = plan.value("frames").toInt(1);
    if (total != frames) { count=total=frames; offset=0; }
    fps = plan.value("fps").toInt(30);
    beats = plan.value("beats").toArray();
    selectedIndex = index;
    ghost = dragging = -1;
    scrubbing = false;
    update();
}

void FightStrip::setPlayhead(int i)
{
    cursor = i;
    reveal(cursor);
    update();
}

void FightStrip::reveal(int time)
{
    if (time < offset || time >= offset+count)
        offset = qBound(0, time-count/3, total-count);
}

double FightStrip::xAt(int frame) const
{
    const int space = width()-laneStart-rightSpace;
    return laneStart + (frame-offset)*double(space)/qMax(1,count-1);
}

int FightStrip::timeAt(double x) const
{
    const int space = width()-laneStart-rightSpace;
    return qBound(0, offset+qRound((x-laneStart)*qMax(1,count-1)/qMax(1,space)),total-1);
}

QPointF FightStrip::handle(int i) const
{
    const auto beat=beats.at(i).toObject();
    return {xAt(beat["frame"].toInt()), beat["actor"].toInt()?76.:44.};
}

int FightStrip::nearest(QPointF pt) const
{
    int best=-1;
    double d=14.;
    for (int i=0;i<beats.size();++i) {
        const auto pos=handle(i);
        const double dist=QLineF(pos,pt).length();
        if (pos.x()>=laneStart-1 && dist<d) {
            best=i;
            d=dist;
        }
    }
    return best;
}

void FightStrip::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(),QColor(0x11151c));
    auto ft=p.font();
    ft.setPixelSize(11); ft.setWeight(QFont::Medium); p.setFont(ft);
    const int w=width();
    for (int i=0;i<2;++i) {
        const int y=i?76:44;
        p.fillRect(QRect(5,y-14,w-10,28),QColor(0x1d242f));
        p.setPen(i?orange:aqua);
        p.drawText(QRect(14,y-12,56,24),Qt::AlignVCenter,i?tr("Actor B"):tr("Actor A"));
    }
    const int units = qMax(1, qCeil(60.*count/qMax(1,w-laneStart-rightSpace)));
    int increment=1;
    for (int value : {1,2,5,10,12,15,24,30,60,120,240,360,600}) {
        increment=value;
        if (value>=units) break;
    }
    for (int i=offset; i<offset+count; ++i) {
        if (i%increment) continue;
        const int x=qRound(xAt(i));
        p.setPen(QColor(0x334050)); p.drawLine(x,25,x,90);
        p.setPen(QColor(0x99a6b7)); p.drawText(QRect(x-18,3,36,22),Qt::AlignCenter,QString::number(i));
    }
    const double x=xAt(cursor);
    if (x>=laneStart-1 && x<w-3) {
        p.setPen(QPen(QColor(0xffdf99),1.));
        p.drawLine(QPointF(x,23),QPointF(x,93));
        p.setBrush(QColor(0xffdf99)); p.setPen(Qt::NoPen);
        p.drawPolygon(QPolygonF{{x-4,22},{x+4,22},{x,27}});
    }
    p.save();
    p.setClipRect(QRect(laneStart-11,26,w-laneStart+9,70));
    for (int i=0;i<beats.size();++i) {
        const auto b=beats.at(i).toObject();
        auto pos=handle(i);
        if (i==dragging && ghost>=0) pos.setX(xAt(ghost));
        if (pos.x()<laneStart-1 || pos.x()>w-rightSpace+1) continue;
        const auto ink=b["actor"].toInt()?orange:aqua;
        const auto active=i==selectedIndex;
        if (active) {
            p.setPen(QPen(ink,1.6)); p.setBrush(Qt::NoBrush);
            p.drawEllipse(pos,10.,10.);
        }
        p.setPen(Qt::NoPen); p.setBrush(ink);
        p.drawPolygon(QPolygonF{pos+QPointF(-6,0),pos+QPointF(0,-6),pos+QPointF(6,0),pos+QPointF(0,6)});
        double next=w-5.;
        if (dragging<0) {
            for (int j=i+1;j<beats.size();++j) {
                const auto q=handle(j);
                if (q.y()==pos.y()) { next=q.x()-11.; break; }
            }
        }
        const double space=next-pos.x()-15.;
        auto move=b["move"].toString().replace('_',' ');
        if (!move.isEmpty()) move[0]=move.at(0).toUpper();
        if (dragging<0 && space>=p.fontMetrics().horizontalAdvance(move)) {
            p.setPen(active ? QColor(0xf6fafc) : QColor(0xafbed0));
            p.drawText(QRectF(pos.x()+13.,pos.y()-10.,space,20.),Qt::AlignVCenter,move);
        }
    }
    p.restore();
    if (dragging>=0 && ghost>=0) {
        const QRectF tag(qBound(3.,xAt(ghost)-26.,w-56.),3,53,20);
        p.fillRect(tag,QColor(0xffdf99));p.setPen(QColor(0x161c26));
        p.drawText(tag,Qt::AlignCenter,QString::number(ghost));
    }
    if (count<total) {
        p.setPen(QColor(0x99a6b7));
        p.drawText(QRect(8,2,54,20),Qt::AlignCenter,QString("%1×").arg(total/double(count),0,'f',1));
    }
}

void FightStrip::mousePressEvent(QMouseEvent* e)
{
    if (e->button()!=Qt::LeftButton || e->position().x()<laneStart-12.) return;
    const auto i=nearest(e->position());
    if (i>=0) {
        emit selected(i);
        dragging=i;
        ghost=beats.at(i).toObject()["frame"].toInt();
    } else {
        scrubbing=true;
        emit scrubbed(timeAt(e->position().x()));
    }
    update();
}

void FightStrip::mouseMoveEvent(QMouseEvent* e)
{
    if (dragging>=0) {
        ghost=timeAt(e->position().x());
        update();
    } else if (scrubbing) emit scrubbed(timeAt(e->position().x()));
    setCursor(dragging>=0?Qt::ClosedHandCursor:nearest(e->position())>=0?Qt::OpenHandCursor:Qt::ArrowCursor);
}

void FightStrip::mouseReleaseEvent(QMouseEvent* e)
{
    if (e->button()!=Qt::LeftButton) return;
    const auto i=dragging, f=ghost;
    ghost=dragging=-1;
    scrubbing=false;
    unsetCursor();
    if (i>=0 && f>=0 && f!=beats.at(i).toObject()["frame"].toInt()) emit retimed(i,f);
    update();
}

void FightStrip::wheelEvent(QWheelEvent* e)
{
    const auto step=e->angleDelta().y()>0 ? 1 : -1;
    const auto position=e->position().x();
    if (e->modifiers() & Qt::ControlModifier) {
        const auto anchor=timeAt(position);
        count=qBound(qMin(total,12), qRound(count*(step>0?.78:1.29)),total);
        offset=qBound(0,offset+anchor-timeAt(position),total-count);
    } else if (e->modifiers() & Qt::ShiftModifier) {
        offset=qBound(0,offset-step*qMax(1,count/8),total-count);
    } else {
        e->ignore();
        return;
    }
    e->accept();
    update();
}

void FightStrip::keyPressEvent(QKeyEvent* e)
{
    if (e->key()==Qt::Key_Escape) { dragging=ghost=-1; scrubbing=false; update(); e->accept(); return; }
    if (e->key()==Qt::Key_Home) { count=total;offset=0;update();e->accept();return; }
    QWidget::keyPressEvent(e);
}
