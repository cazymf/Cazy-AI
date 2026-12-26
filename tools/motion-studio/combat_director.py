"""Compose original paired movement from a small, data-only action outline.

A local language model can supply *what* should happen. It never supplies
filenames, programs, frame indices or transforms. This planner owns physical
timing, turn-taking, guard sides, staging and the optional reference clock.
"""
from __future__ import annotations

from math import ceil, isfinite
from random import Random

from combat_solver import air_margins, parse

MOVES = ("jab", "cross", "hook", "kick", "air_kick", "slash")
RESPONSES = ("block", "hit", "dodge", "evade")
STYLES = ("unarmed", "blades", "mixed")
PACES = ("measured", "flow", "rapid")
ENERGY = {"quick": .84, "normal": 1., "heavy": 1.29}
ANGLES = ("auto", "wide", "low", "orbit", "close", "high", "follow", "keep")


def _checked(recipe, fps, count):
    if type(fps) is not int or fps not in (24, 30, 60) or type(count) is not int or not fps <= count <= 30*fps:
        raise ValueError("Choose 1 to 30 seconds at 24, 30 or 60 fps.")
    if not isinstance(recipe, dict) or set(recipe) - {"style", "pace", "outline", "links", "variation"}:
        raise ValueError("Unsupported direction controls.")
    if recipe.get("style") not in STYLES or recipe.get("pace") not in PACES:
        raise ValueError("Choose an available fighting style and pace.")
    if type(recipe.get("links")) is not bool or type(recipe.get("variation")) is not int or not 1 <= recipe["variation"] <= 99999:
        raise ValueError("Check the variation number and linking option.")
    outline = recipe.get("outline")
    if not isinstance(outline, list) or len(outline)>16:
        raise ValueError("Use up to sixteen key moves per outline.")
    for item in outline:
        if (not isinstance(item, dict) or set(item) - {"actor", "move", "response", "energy", "shot", "side"}
                or item.get("actor") not in ("A", "B") or item.get("move") not in MOVES
                or item.get("response") not in RESPONSES or item.get("energy") not in tuple(ENERGY)
                or item.get("side","auto") not in ("auto","L","R") or item.get("shot", "auto") not in ANGLES):
            raise ValueError("A proposed action was not recognized. Shorten the direction or choose guided mode.")
    if not outline and not recipe["links"]:
        raise ValueError("Supply at least one key move or allow the planner to connect actions.")


def _row(item, key=True):
    return dict(actor=int(item["actor"]=="B"), move=item["move"], response=item["response"],
                power=ENERGY[item["energy"]], shot=item.get("shot", "auto"), key=key, side=item.get("side","auto"))


def _select(rng, values):
    choices, weights=zip(*values)
    return rng.choices(choices, weights=weights, k=1)[0]


def _motion(rng, style, actor, before, end, sockets):
    """Weight combinations by guard state. Alternate leads after evasions."""
    prev = before["move"] if before else ""
    counter = before and actor != before["actor"]
    if style == "blades":
        options = [("slash", 9), ("kick", 1 if counter else 0)]
    elif style == "mixed":
        options = [("slash", 4), ("kick", 3), ("jab", 1), ("hook", 1.3),
                   ("air_kick", .45 if sockets > 5 else 0)]
    else:
        options = [("jab", 4 if prev not in ("jab","kick") else .3), ("cross", 5 if prev=="jab" else 2),
                   ("hook", 3 if counter else 1), ("kick", 2.3 if prev!="kick" else 0),
                   ("air_kick", .55 if sockets > 5 and prev!="kick" else 0)]
    if end:
        options = [(m,w) for m,w in options if m not in ("jab","air_kick")]
    if prev and style!="blades":
        options = [(m, w if m!=prev else min(.02,w)) for m,w in options]
    move = _select(rng,options)
    if end:
        response = "hit"
    elif before and before["response"]=="hit":
        response = _select(rng,[("block",4),("evade",2),("dodge",3)])
    else:
        response = _select(rng,[("block",5),("dodge",2),("evade",1.5),("hit",1.6)])
    if move in ("kick","hook") and response=="dodge":
        response = "evade"
    heavy = end or move in ("kick","air_kick") or response=="hit"
    energy = "heavy" if heavy else rng.choice(("normal","quick","normal"))
    row = _row(dict(actor="AB"[actor],move=move,response=response,energy=energy),False)
    row["power"] = round(min(1.48,row["power"]+rng.uniform(-.08,.09)),2)
    return row


def _sequence(recipe, amount, rng):
    outline = [_row(b) for b in recipe["outline"]]
    if len(outline)==amount:
        return outline
    if len(outline)>1:
        fixed = {round(j*(amount-1)/(len(outline)-1)):e for j,e in enumerate(outline)}
    elif outline:
        fixed = {amount-1:outline[0]}
    else:
        fixed = {}
    rows=[]
    opening=rng.randrange(2)
    for i in range(amount):
        previous = rows[-1] if rows else None
        if i in fixed:
            row = fixed[i]
        else:
            if previous:
                turn = previous["response"] in ("dodge","evade") or rng.random() < (.45 if previous["response"]=="block" else .28)
                if i>1 and rows[-2]["actor"]==previous["actor"]:
                    turn=True
                actor = previous["actor"] ^ int(turn)
            else:
                actor=opening
            row = _motion(rng,recipe["style"],actor,previous,i==amount-1,amount-i)
        rows.append(row)
    return rows


def _gaps(rows,fps):
    lead,tail=air_margins(fps)
    before = lead if rows[0]["move"]=="air_kick" else ceil(.34*fps) if rows[0]["move"] in ("kick","slash") else ceil(.25*fps)
    after = tail if rows[-1]["move"]=="air_kick" else ceil(.32*fps)
    # Keep authored outlines and short takes valid. Reserve extra frames
    # around automatic links for the recovery and the next support transfer.
    padded=len(rows)>2 and any(not row["key"] for row in rows)
    if padded and rows[0]["move"]=="kick":
        before=max(before,ceil(.4*fps))
    if padded and rows[-1]["move"]=="kick":
        after=max(after,ceil(.42*fps))
    result=[]
    for a,b in zip(rows,rows[1:]):
        air=(tail if a["move"]=="air_kick" else 0)+(lead if b["move"]=="air_kick" else 0)
        spacing=ceil(fps/5) if "evade" in (a["response"],b["response"]) else ceil(fps/6)
        # Protect the pivot when a previous attack occupied the same leg.
        if a["move"]=="kick" or b["move"]=="kick":
            spacing=max(spacing,ceil(fps*.30))
        if a["move"]=="slash" or b["move"]=="slash":
            spacing=max(spacing,ceil(fps*.32))
        if a["response"]=="hit":
            spacing=max(spacing,ceil(fps*.27))
        if padded and not (a["key"] and b["key"]):
            moves=(a["move"],b["move"])
            seconds=.25
            if "kick" in moves:
                seconds=.37
            elif "slash" in moves:
                seconds=.35
            elif a["response"]=="hit":
                seconds=.30
            spacing=max(spacing,ceil(seconds*fps))
        result.append(max(spacing,air))
    return before,result,after


def _timing(rows,fps,count,pace,rng):
    before,gaps,after = _gaps(rows,fps)
    minimum=before+sum(gaps)+after+1
    if minimum>count:
        return None,minimum
    if len(rows)==1:
        return [max(before,min(count-1-after,round(.52*count)))],minimum
    # Spread spare time across set-up, delayed answers and recovery. Consecutive
    # attacks in the same combination are closer than changes of initiative.
    weights=[1.4]
    for i,(a,b) in enumerate(zip(rows,rows[1:])):
        w=.38 if a["actor"]==b["actor"] else .84
        if a["response"]=="hit":
            w+=.5
        if b["move"] in ("kick","slash"):
            w+=.25
        if i%4==2:
            w+=.95 if pace=="rapid" else .47
        if i==len(rows)-2:
            w+=.65
        weights.append(w*rng.uniform(.77,1.25))
    weights.append(1.4)
    free=count-minimum
    norm=sum(weights)
    at=before
    result=[]
    weight=0.
    for i in range(len(rows)):
        if i:
            at+=gaps[i-1]
        weight+=weights[i]
        result.append(at+round(free*weight/norm))
    return result,minimum


def _avoid(rhythm,fps,count):
    """Reference timing is advisory. Never shift the artist's reference itself."""
    blocked=set()
    holds=set()
    if rhythm:
        radius=round(.055*fps)
        for cut in rhythm.get("cuts",[]):
            blocked.update(range(cut-radius,cut+radius+1))
        for kind in ("dark","transitions"):
            for first,last in rhythm.get(kind,[]):
                blocked.update(range(max(first,0),min(last+1,count)))
        for first,last in rhythm.get("holds",[]):
            holds.update(range(max(0,first+1),min(last+1,count)))
    return blocked,holds


def _snap(rows,ideal,fps,count,rhythm):
    """Global ordered assignment, with a free option when bursts do not fit."""
    if not rhythm:
        return ideal,[]
    lead,gaps,tail=_gaps(rows,fps)
    bursts = {v["frame"]:v["strength"] for v in rhythm.get("bursts",[])
              if 0<=v["frame"]<count and isfinite(v["strength"]) and 0<v["strength"]<=1.}
    near_cut,holds=_avoid(rhythm,fps,count)
    if not bursts and not near_cut and not holds:
        return ideal,[]
    limit = round(.25*fps)
    costs={-1:0.}
    previous=[]
    for i,(row,nominal) in enumerate(zip(rows,ideal)):
        # O(mark count × frames in a bounded neighbourhood). A predecessor
        # must satisfy exact minimum spacing including aerial takeoff/landing.
        values=sorted(costs.items())
        index=0
        best,source=float("inf"),None
        gap=gaps[i-1] if i else 1
        costs={}
        back={}
        for f in range(max(lead,nominal-limit),min(count-tail,nominal+limit+1)):
            while index<len(values) and values[index][0]<=f-gap:
                if values[index][1]<best:
                    source,best=values[index]
                index+=1
            if source is None:
                continue
            strength=bursts.get(f,0.)
            closeness=((f-nominal)/max(1,limit))**2
            cost=closeness + (2. if f in near_cut else .58 if f in holds else 0.) - strength*(1.95 if row["key"] else 1.58)
            costs[f]=best+cost
            back[f]=source
        previous.append(back)
    if not costs:
        return ideal,[]
    current=min(costs,key=costs.get)
    choice=[]
    for back in reversed(previous):
        choice.append(current)
        current=back[current]
    choice.reverse()
    return choice,[i for i in choice if i in bursts and i not in near_cut]



def _staging(rows,marks,recipe,rng,fps,rhythm):
    blades=any(b["move"]=="slash" for b in rows)
    grip=[rng.choices(("R","L"),(.8,.2))[0] for _ in range(2)]
    flexible=[]
    for actor in (0,1):
        hands={b["side"] for b in rows if b["actor"]==actor and b["move"]=="slash" and b["side"]!="auto"}
        if len(hands)>1:
            raise ValueError("Use a single sword hand per actor in the same take.")
        if not any(b["move"]=="slash" and b["actor"]==actor for b in rows):
            # Match combat_solver.parse's fallback for a defending-only blade.
            grip[actor]="R"
        elif hands:
            grip[actor]=hands.pop()
        elif blades:
            busy={b["side"] for b in rows if b["actor"]==actor and b["move"] in ("jab","cross","hook") and b["side"]!="auto"}
            if len(busy)==1:
                grip[actor]="L" if "R" in busy else "R"
            elif not busy:
                flexible.append(actor)
    # A blocked punch uses the defender's opposite hand. Reserve both
    # free hands when the key moves leave a choice of sword side.
    if flexible and grip[0]==grip[1] and any(b["move"] in ("jab","hook","cross")
                                            and b["response"]=="block" for b in rows):
        grip[flexible[-1]]="L" if grip[0]=="R" else "R"
    side=["L","R"]
    cuts=(rhythm or {}).get("cuts",[])
    last_cut=0
    result=[]
    for i,(b,frame) in enumerate(zip(rows,marks)):
        actor=b["actor"]
        move=b["move"]
        if move=="slash":
            hand=grip[actor]
        elif blades and move not in ("kick","air_kick"):
            hand="R" if grip[actor]=="L" else "L"
        elif blades and b["response"]=="block":
            hand=grip[1-actor]
        elif b["response"]=="dodge" and move=="kick":
            hand=grip[1-actor] if blades else ("R" if actor==0 else "L")
        elif b["response"]=="dodge" and move in ("jab","hook","cross"):
            hand="L"
        else:
            hand=side[actor]
        if b["side"]!="auto":
            if blades and move in ("jab","cross","hook") and b["side"]==grip[actor]:
                raise ValueError("This punch needs the sword hand. Switch it to the free hand or separate the takes.")
            hand=b["side"]
        side[actor]="R" if hand=="L" else "L"
        shot=b["shot"]
        # Nearby reference cuts inform angle choices, never force a cut onto
        # a strike. The camera director still owns shot boundaries.
        if shot=="auto" and i and frame-last_cut>=fps*.55 and any(0<frame-c<=.32*fps for c in cuts):
            shot="orbit" if move=="slash" else "low" if "kick" in move else "follow"
        if shot not in ("auto","keep"):
            last_cut=frame
        windup={"rapid":.88,"flow":.98,"measured":1.08}[recipe["pace"]]
        windup+=.1 if b["power"]>1.15 else 0.
        windup=round(windup+rng.uniform(-.04,.04),2)
        if (i and move in ("jab","cross") and actor != rows[i-1]["actor"]
                and rows[i-1]["response"] in ("dodge","evade")
                and (frame-marks[i-1])*30 < 17*fps):
            # Let the counter unwind from the previous slip before extending.
            # Store this choice on the beat so manual timing stays editable.
            windup=max(.99,windup)
        result.append(dict(actor=actor,move=move,response=b["response"],frame=frame,
                           power=b["power"],shot=shot,side=hand,
                           windup=windup,
                           pressure=round(rng.uniform(-.14,.26),2),
                           stance=round(rng.uniform(.95,1.07),2)))
    return result


def direct(recipe, fps, count, rhythm=None):
    """Return a standard editable plan and a small, inspectable decision trace."""
    _checked(recipe,fps,count)
    if recipe["outline"] and not any(b["move"]=="slash" for b in recipe["outline"]):
        recipe=dict(recipe,style="unarmed")
    rate={"measured":1.50,"flow":2.13,"rapid":2.84}[recipe["pace"]]
    if recipe["style"]=="blades":
        rate*=.85
    n=len(recipe["outline"])
    desired=max(1,n,round(count/fps*rate)) if recipe["links"] else n
    avoid,_=_avoid(rhythm,fps,count)
    chosen=None
    first_feasible=None
    for amount in range(desired,max(n,1)-1,-1):
        if first_feasible is not None and amount<first_feasible-2:
            break
        rng=Random(104729*recipe["variation"]+amount)
        rows=_sequence(recipe,amount,rng)
        marks,minimum=_timing(rows,fps,count,recipe["pace"],rng)
        if marks is not None:
            if first_feasible is None:
                first_feasible=amount
            marks,snapped=_snap(rows,marks,fps,count,rhythm)
            blocked=sum(f in avoid for f in marks)
            rank=(blocked,-amount,-len(snapped))
            if chosen is None or rank<chosen[0]:
                chosen=rank,amount,rows,marks,snapped,rng
            # Drop at most two optional links to avoid placing a strike on a cut.
            if not blocked:
                break
    if chosen is None:
        raise ValueError(f"Allow at least {minimum} frames ({minimum/fps:.2f} seconds) for this outline, "
                         "or use fewer moves.")
    rank,amount,rows,marks,snapped,rng=chosen
    plan=dict(fps=fps,frames=count,beats=_staging(rows,marks,recipe,rng,fps,rhythm))
    parse(plan)
    summary=dict(keys=[mark for mark,row in zip(marks,rows) if row["key"]],
                 linked=amount-n,matched=snapped,bursts=len((rhythm or {}).get("bursts",[])),
                 cuts=len((rhythm or {}).get("cuts",[])),sampled=(rhythm or {}).get("sampled",0),
                 warnings=(rhythm or {}).get("warnings",[]))
    if rank[0]:
        summary["warnings"]=list(summary["warnings"])+[f"Review {rank[0]} marks near a cut or transition."]
    return plan,summary


def propose(recipe,fps,count,rhythm=None,cancelled=lambda: False):
    """Try a limited number of alternate links when geometry raises a flag.

    Authored beats, their order and requested outcomes always survive. Manual
    edits to an existing plan never enter this search.
    """
    from combat_solver import solve
    _checked(recipe,fps,count)
    best=None
    attempts=0
    for i in range(3 if count<=600 else 2):
        if cancelled():
            raise InterruptedError("Direction stopped.")
        variation=(recipe["variation"]-1+i)%99999+1
        try:
            plan,summary=direct(dict(recipe,variation=variation),fps,count,rhythm)
        except ValueError:
            # A different set of connectors may remove an actor's only slash
            # and change their implicit sword hand. Retain any valid take.
            if best is not None:
                continue
            raise
        take=solve(plan)
        report=take["report"]
        warnings=report["warnings"]
        if cancelled():
            raise InterruptedError("Direction stopped.")
        gaps=sum(1 for b in report["contacts"] if b.get("hit_body_gap_mm",0)>0 or (b.get("error_mm") or 0)>=12.)
        fast = report["fast_intervals"]
        rank=(gaps,len(warnings),max((v["speed_mps"] for v in fast),default=0.),
              len(report["grip_exceptions"])+len(fast),
              round(report["max_plant_drift_mm"],2),-len(summary["matched"]))
        attempts+=1
        if best is None or rank<best[0]:
            best=(rank,plan,summary,report,variation,warnings)
        if not warnings or (recipe["outline"] and not recipe["links"]):
            break
    _,plan,summary,report,variant,warnings=best
    summary.update(attempts=attempts,variation=variant,
                   max_error_mm=report["max_contact_error_mm"],max_plant_mm=report["max_plant_drift_mm"])
    summary["warnings"]=list(summary["warnings"])+warnings
    return plan,summary
