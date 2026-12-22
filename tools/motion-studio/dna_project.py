"""Compile a path-free Edit DNA profile to ordinary CAI schema 4 events."""
import copy
import math
import re

import numpy as np

from dna_vision import bound


def ms(t):
    return round(1000*t)


def validate(dna):
    if dna.get('format')!='cazy-edit-dna' or dna.get('version')!=1:
        raise ValueError('Expected Edit DNA version 1')
    shots=dna['shots']
    if not isinstance(shots,list) or not 1<=len(shots)<=20000:
        raise ValueError('Invalid shot count')
    end=0
    for s in shots:
        if abs(ms(s['start'])-end)>1 or not end<ms(s['end'])<=86400000:
            raise ValueError('Shots must be contiguous and ordered with positive durations')
        end=ms(s['end'])
        if len(s.get('curve',[]))>128 or not isinstance(s.get('effects',[]),list):
            raise ValueError('Invalid motion data')
    if abs(end-ms(dna['duration']))>1:
        raise ValueError('Last cut must end at the profile duration')
    if len(dna.get('titles',[]))>10000:
        raise ValueError('Too many titles')
    for title in dna.get('titles',[]):
        if not 0<=ms(title['start'])<ms(title['end'])<=end or len(title['text'])>4096:
            raise ValueError('Invalid title length or timing')


def transform(x=0,y=0,scale=1,rotation=0,opacity=1):
    return dict(x=bound(x,-1,1),y=bound(y,-1,1),scale=bound(scale,.1,3),
                rotation=bound(rotation,-180,180),opacity=bound(opacity))


def keys(pairs,duration):
    values={int(bound(round(t),0,duration)):v for t,v in pairs}
    return [dict(timeMs=t,transform=values[t],ease=[.18,.82]) for t in sorted(values)]


def event(path,track,start,length,source=0,offset=0):
    return dict(path=path,track=track,timelineMs=start,inMs=offset,outMs=offset+length,
                sourceMs=source or offset+length,transform=transform(),speed=1,volume=0,
                saturation=1,contrast=1,titleColor='#ffffff',titleSize=72)


def velocity(start,length,duration,amount):
    # CAI integrates reciprocal linear rates in source time. Normalize to the exact requested length.
    mid=length//2
    rates=[1+amount,1-amount,1+amount*.36]
    elapsed=sum(width*math.log(b/a)/(b-a) for a,b,width in zip(rates,rates[1:],[mid,length-mid]))
    return [dict(sourceMs=start+offset,rate=v*elapsed/duration) for offset,v in zip([0,mid,length],rates)]


def pick(s,library,used,creative,override,duration):
    candidates=[]
    for path,p in library.items():
        if override and override['path']!=path:
            continue
        for c in p['shots']:
            length=c['end']-c['start']
            cost=0
            for field,weight in [('spread',4),('x',1.3),('y',1.3),('exposure',.8),
                                 ('contrast',.55),('saturation',.5),('dx',6),('dy',6),
                                 ('red',.24),('green',.24),('blue',.24)]:
                cost+=weight*abs(s['features'][field]-c['features'][field])
            cost+=.62*abs(math.log((s['motion']+.12)/(c['motion']+.12)))
            if not p['still']:
                cost+=.44*abs(math.log(max(.001,length/duration)))
                cost+=.12*(1-creative)*min(3,abs(s['start']-c['start']))
                if length<duration*.26:cost+=8
            cost+=(.62+.65*creative)*used.get((path,c['start']),0)
            if override:
                t=float(override.get('start',0))
                if not p['still'] and not 0<=t<p['duration']:
                    raise ValueError('Manual start is outside replacement footage')
                if not p['still'] and not c['start']<=t<c['end']:
                    continue
                cost=0
            candidates.append((cost,path,c['start'],c))
    if not candidates:
        raise ValueError('Choose a valid library entry for the manual shot')
    cost,path,t,c=min(candidates,key=lambda x:x[0])
    used[path,t]=used.get((path,t),0)+1
    return path,c,round(math.exp(-cost/3),3)


def animate_fx(clip,shot,duration,drive,beat,options,adjust):
    cue=shot['transition']
    fx=shot.get('effects',[])
    strength=bound(drive*adjust['motion'],0,2.5)
    whip=cue.startswith('whip')
    hit=whip or 'flash' in fx or 'shake' in fx
    frames=shot.get('curve',[])
    if options.get('motion',True) and strength:
        points=[]
        samples=frames[1:] or [{}]
        pan=tilt=angle=zoom=0.
        impulses=[0,.038,.083,.15,.25,.5,.75,1]
        for k in impulses:
            t=round(duration*k)
            n=int(len(samples)*k)
            pan,tilt,angle,zoom=[sum(bound(x.get(name,0),-cap,cap) for x in samples[:n])
                                for name,cap in [('dx',.04),('dy',.04),('rotation',1.2),('zoom',.03)]]
            shock=max(0,1-abs(t-beat)/150) if beat is not None else 0
            if hit:shock=max(shock,max(0,1-t/135))
            shock*=math.cos(t*.057)*strength
            x=bound(pan*.26,-.052,.052)*strength+.013*shock
            y=bound(tilt*.26,-.052,.052)*strength-.009*shock
            roll=bound(angle*.33,-3,3)*strength+shock*.75
            scale=1+max(abs(x),abs(y))*2.1+abs(roll)*.024+abs(shock)*.023
            scale+=bound(zoom*.4,0,.13)*strength
            points.append((t,transform(x,y,scale,roll)))
        clip['keyframes']=keys(points,duration)
    if not options.get('fx',True) or drive==0:
        return
    stack=clip['creativeEffects']=[]
    def pulse(name,value,base):
        last=min(duration-1,max(42,shot.get('transitionMs',70)))
        item=dict(id=name,value=value)
        if last>2:
            item['keys']=[dict(timeMs=0,value=value),dict(timeMs=int(last),value=base)]
        stack.append(item)
    power=bound(drive*adjust['fx'],0,2.5)
    if whip or 'directional blur' in fx:
        pulse('blur.vertical' if cue=='whip-y' else 'blur.horizontal',bound(14*power,.1,29),.1)
    if 'RGB split' in fx or whip:
        pulse('retro.rgb',int(bound(round(5*power),1,30)),1)
    if 'lens' in fx or whip:
        pulse('distort.lens',-.075*power,0.)
    if 'grain' in fx:
        stack.append(dict(id='retro.grain',value=int(bound(6*power,1,30))))
    if 'vignette' in fx:
        stack.append(dict(id='color.vignette',value=bound(.42*power,.01,1.2)))
    if 'flash' in fx:
        pulse('color.exposure',min(1.15,.48*power),0.)
    if 'glow' in fx:
        clip['effect']=3


def compile_edit(dna,library,song,audio,opts,adjust):
    validate(dna)
    width,height=[int(bound(dna[k]//2*2,16,cap)) for k,cap in [('width',7680),('height',4320)]]
    fps=int(bound(round(dna['fps']),1,240))
    length=ms(dna['duration'])
    mode=opts.get('mode','Faithful')
    creative=bound(opts.get('creativity',0))
    if mode=='Creative':creative=max(.65,creative)
    power=bound(opts.get('intensity',1),0,2)*(1+creative*.26)
    clips=[];used={};matches=[]
    if song:
        audio_event=event(song,-1,0,length)
        audio_event.update(volume=1,music={'bpm':bound(audio.get('bpm',0),0,400),
            **{k:sorted({ms(t) for t in audio.get(k,[]) if 0<=ms(t)<length})[:8192]
               for k in ('beats','transients','bassHits')}})
        clips.append(audio_event)
    beats=sorted({ms(t) for t in audio.get('beats',[])+audio.get('bassHits',[])})
    prev=None
    for i,s in enumerate(dna['shots']):
        start,end=ms(s['start']),ms(s['end'])
        duration=end-start
        transition=s['transition']
        overlap=0
        if prev and transition in ('fade','fadeblack','fadewhite','dissolve','wipeleft','wiperight','zoomin','radial','hblur'):
            overlap=int(min(max(100,s.get('transitionMs',130)),duration//2,(start-prev['timelineMs'])//2))
            if overlap<100:overlap=0
        start-=overlap;duration+=overlap
        manual=opts.get('overrides',{}).get(str(i))
        path,c,confidence=pick(s,library,used,creative,manual,duration/1000)
        p=library[path]
        still=p['still']
        total=ms(p['duration']) if not still else duration
        offset=ms(manual.get('start',0) if manual else c['start']) if not still else 0
        available=total-offset
        desired=duration if still or manual else min(duration*1.55,max(duration*.55,ms(c['end']-c['start'])))
        take=min(available,round(desired))
        if take*10<duration:
            if manual:raise ValueError(f'Shot {i+1} needs more source material')
            offset=max(0,total-duration);take=total-offset
        if take*10<duration:raise ValueError(f'Shot {i+1} needs longer replacement footage or a still')
        clip=event(path,0,start,take,total,offset)
        clip['speed']=take/duration
        if overlap:clip['transition']=dict(style=transition,durationMs=overlap,offsetMs=0)
        if opts.get('motion',True) and not still and duration>=160 and take>=5 and .3<take/duration<2.4 and power and (
                'velocity' in s['effects'] or transition.startswith('whip') or creative>.6):
            clip['velocity']=velocity(offset,take,duration,bound(.18*power,.02,.44))
        if opts.get('grade',True):
            for key,feature,weight,low,high in [('brightness','exposure',.57,-.25,.25),('contrast','contrast',.68,.62,1.5),('saturation','saturation',.85,.4,1.65)]:
                delta=(s['features'][feature]-c['features'][feature])*weight
                clip[key]=bound((0 if key=='brightness' else 1)+delta+adjust.get(key,0),low,high)
        beat=next((b-start for b in beats if start<=b<end),None)
        animate_fx(clip,s,duration,power,beat,opts,adjust)
        clips.append(clip);prev=clip
        matches.append(dict(shot=i+1,file=path,inMs=offset,confidence=confidence,manual=bool(manual)))
        if opts.get('fx',True) and power and not overlap and duration>=140 and ('flash' in s['effects'] or 'glow' in s['effects']):
            # An independent masked source duplicate, aligned with the base event.
            light=copy.deepcopy(clip)
            light.update(track=1,blend=2,mask=2,maskWidth=.98,maskHeight=.95,maskFeather=.42,
                         creativeEffects=[dict(id='blur.gaussian',value=9)],brightness=.18)
            k=light.get('keyframes') or keys([(0,transform()),(duration,transform())],duration)
            for key in k:
                key['transform']['opacity']=bound(.35*power*(1-key['timeMs']/125),0,.77)
            light['keyframes']=k
            clips.append(light)
    if opts.get('typography',True):
        for title in dna.get('titles',[]):
            text=title['text'].strip()
            if not text or title.get('confidence',1)<.5:continue
            begin=ms(title['start']);span=ms(title['end'])-begin
            color=title.get('color','#ffffff')
            if not re.fullmatch('#[a-fA-F0-9]{6}',color):color='#ffffff'
            item=event('',2,begin,span)
            size=bound(title.get('size',.065),.008,.8)
            scale=bound(size*height/72,.15,2.7)
            x=title.get('x',.5)-.5;y=title.get('y',.5)-.5
            style=dict(family=title.get('family','Segoe UI')[:100],glowColor=color,outlineColor='#101320',
                       glowRadius=round(creative*5),outlineWidth=int(title.get('outline',0)),
                       letterSpacing=round(creative*4),bold=title.get('bold',True),revealMs=min(span//3,180))
            pts=[(0,transform(x,y,scale*(1+.11*power),0,.77))]
            for sample in title.get('samples',[])[:48]:
                pts.append((ms(sample['time'])-begin,transform(sample['x']-.5,sample['y']-.5,
                            scale*sample['size']/size,sample.get('rotation',0))))
            pts.extend([(min(span//3,110),transform(x,y,scale)),(span,transform(x,y,scale*(1+creative*.07)))])
            item.update(title=text,titleColor=color,titleSize=72,titleStyle=style,keyframes=keys(pts,span))
            clips.append(item)
    project=dict(format='cazy-ai',schema=4,media=list(dict.fromkeys(c['path'] for c in clips if c['path'])),
                 videoTracks=3,audioTracks=2,masterVolume=1,
                 canvas=dict(width=width,height=height,fps=fps,mode=0,blur=50,brightness=85),clips=clips)
    return project,matches
