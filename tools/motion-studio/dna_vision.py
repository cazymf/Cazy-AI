"""CPU proxy analysis. No paths in the reusable profile."""
import math
from pathlib import Path

import cv2 as cv
import numpy as np

IMAGE = {'.jpg', '.png', '.jpeg', '.webp', '.bmp', '.tiff', '.tif'}
cv.setNumThreads(2)


def bound(x, lo=0., hi=1.):
    return float(np.clip(x, lo, hi))


def scan(path, tick, quality=False, limit=None):
    still = Path(path).suffix.lower() in IMAGE
    cap = cv.VideoCapture(str(path))
    fps = float(cap.get(cv.CAP_PROP_FPS))
    total = cap.get(cv.CAP_PROP_FRAME_COUNT)
    if not cap.isOpened() or not 0 < fps <= 240:
        raise ValueError("Cannot decode or unsupported frame rate: " + Path(path).name)
    side = 448 if quality else 288
    last = small = prevhist = None
    rows = []
    try:
        while not limit or len(rows) / fps < limit - .0001:
            ok, frame = cap.read()
            if not ok:
                break
            if len(rows) % 8 == 0:
                tick(min(.99, len(rows)/max(1,total)), 'Tracking frame %d' % (len(rows)+1))
            h,w = frame.shape[:2]
            if last is None:
                W,H=w,h
                size = (max(32,round(side*w/max(h,w))),max(32,round(side*h/max(h,w))))
                y,x = np.indices(size[::-1],dtype='f')
                edge = np.hypot(x/size[0]-.5,y/size[1]-.5)>.52
            img = cv.resize(frame,size,interpolation=cv.INTER_AREA)
            gray = cv.cvtColor(img,cv.COLOR_BGR2GRAY)
            hsv = cv.cvtColor(img,cv.COLOR_BGR2HSV)
            hist = cv.calcHist([img],[0,1,2],None,[5]*3,[0,256]*3)
            hist /= hist.sum()
            low = cv.resize(gray,(24,16),interpolation=cv.INTER_AREA)
            gx,gy = [cv.Sobel(gray,cv.CV_32F,i,1-i) for i in (1,0)]
            energy = np.hypot(gx,gy)
            # Composition proxy from foreground contrast and edges, not an identity label.
            weights = np.minimum(energy,165)+np.abs(gray.astype('f')-np.median(gray[edge]))*.5+.01
            mass = weights.sum()
            cx,cy = (weights*x).sum()/mass, (weights*y).sum()/mass
            spread = math.sqrt((weights*((x-cx)**2+(y-cy)**2)).sum()/mass)/side
            blur = cv.Laplacian(gray,cv.CV_32F).var()
            diff = change = pan = tilt = roll = zoom = motion = support = 0.
            if last is not None:
                diff = cv.absdiff(gray,last).mean()/255
                change = cv.compareHist(hist,prevhist,cv.HISTCMP_BHATTACHARYYA)
                pts = cv.goodFeaturesToTrack(last,220 if quality else 100,.013,6)
                if pts is not None and len(pts)>=6:
                    nxt,status,err = cv.calcOpticalFlowPyrLK(last,gray,pts,None,winSize=(17,17),maxLevel=3)
                    good = (status.ravel()==1)&(err.ravel()<34)
                    a,b = pts.reshape(-1,2)[good],nxt.reshape(-1,2)[good]
                    if len(a)>=5:
                        motion = np.percentile(np.linalg.norm(a-b,axis=1),75)*fps/side
                        mat,mask = cv.estimateAffinePartial2D(a,b,method=cv.RANSAC,ransacReprojThreshold=2.)
                        if mat is not None:
                            support = mask.sum()/len(pts)
                            if support>.22:
                                mid = np.array(size)/2
                                pan,tilt = (mat[:,:2]@mid+mat[:,2]-mid)/size
                                roll = math.degrees(math.atan2(mat[1,0],mat[0,0]))
                                zoom = math.hypot(*mat[:,0])-1
            # Fringing estimate only at high contrast borders.
            border = energy>130
            fringe = 0.
            if border.sum()>16:
                red = cv.Sobel(img[:,:,2],cv.CV_32F,1,0)
                blue = cv.Sobel(img[:,:,0],cv.CV_32F,1,0)
                errors = [np.mean(np.abs(red[border]-np.roll(blue,k,axis=1)[border])) for k in range(-2,3)]
                fringe = (errors[2]-min(errors))/(errors[2]+1)
            v = [diff, change, gray.mean()/255, gray.std()/128,hsv[:,:,1].mean()/255,
                 cx/size[0],cy/size[1],spread,pan,tilt,roll,zoom,motion,support,
                 blur,np.mean(abs(gx)),np.mean(abs(gy)),fringe,
                 (gray[~edge].mean()-gray[edge].mean())/255,
                 np.mean(np.abs(gray.astype('f')-cv.GaussianBlur(gray,(3,3),0))[energy<20]) if np.any(energy<20) else 0,
                 (gray>242).mean(), *np.mean(img,axis=(0,1))[::-1]/255]
            rows.append(v)
            last,small,prevhist = gray,low,hist
            if still:
                break
    finally:
        cap.release()
    if not rows:
        raise ValueError('No frames: '+Path(path).name)
    return dict(fps=fps,width=W,height=H,still=still,duration=round(len(rows)/fps,6),data=np.nan_to_num(rows))


FIELDS='difference histogram exposure contrast saturation x y spread dx dy rotation zoom flow support detail horizontal vertical fringe vignette noise highlights red green blue'.split()


def vector(row):
    return dict(zip(FIELDS,map(float,np.round(row,6))))


def describe(scan):
    a=scan['data']
    fps=scan['fps']
    count=len(a)
    delta=a[:,0]+.28*a[:,1]
    candidates=[]
    flashes=[]
    for i in range(1,count):
        local=delta[max(0,i-8):i+9]
        base=np.median(local)
        if i+1<count and abs(a[i,2]-a[i-1,2])>.15 and abs(a[i+1,2]-a[i-1,2])<.07:
            flashes.append(i)
            continue
        if i-1 in flashes:
            continue
        if delta[i] >= max(local[max(0,min(i,8)-1):min(i,8)+2]) and (
                delta[i] > max(.045,base*1.85) or delta[i]>.21 or
                (delta[i]>.055 and a[i,13]<.11 and delta[i]>1.28*base)):
            candidates.append((delta[i]/(.022+base),i))
    cuts=[0,count]
    for score,i in sorted(candidates,reverse=True):
        if min(abs(i-j) for j in cuts)>=max(2,round(.095*fps)):
            cuts.append(i)
    cuts.sort()
    shots=[]
    for start,end in zip(cuts,cuts[1:]):
        frames=a[start:end]
        med=np.median(frames,axis=0)
        event=a[max(0,start-2):min(count,start+3)]
        detail=np.median(a[max(0,start-9):start+10,14])
        dip=event[:,14].min()/max(1,detail)
        idx=event[:,14].argmin()
        horizontal=event[idx,15]/(event[idx,16]+.001)<med[15]/(med[16]+.001)
        impact=bool(start and (dip<.48 or abs(med[2]-shots[-1]['features']['exposure'])>.22))
        change='cut'
        if start and dip<.48 and detail>30:
            change='whip-x' if horizontal else 'whip-y'
        elif start and min(event[:,2])<.05 and med[2]>.09:
            change='fadeblack'
        elif start and sum(event[:,0]>.04)>=4 and np.median(event[:,13])<.33:
            change='dissolve'
        frozen=frames[1:,0]<.0018
        freeze=len(frozen)>2 and np.mean(frozen)>.8
        effects=[]
        if change.startswith('whip'):effects.append('directional blur')
        if med[17]>.055:effects.append('RGB split')
        if med[18]>.15:effects.append('vignette')
        if med[19]>2.2:effects.append('grain')
        if np.abs(frames[:,11]).max()>.022:effects.append('zoom')
        if impact or any(start<=i<end for i in flashes):effects.append('flash')
        if len(frames)>2 and np.std(frames[1:,8:10])>.009:effects.append('shake')
        motion=np.percentile(frames[1:,12],75) if len(frames)>1 else 0
        if motion>.32 and np.ptp(frames[:,12])>.34:effects.append('velocity')
        stride=max(1,int(np.ceil((end-start)/64)))
        keys=[]
        for i in sorted(set(range(start,end,stride))|{end-1}):
            key=vector(a[i])
            key['time']=round((i-start)/fps,6)
            keys.append(key)
        span=max(1,int((event[:,14]<detail*.55).sum()))
        shots.append(dict(start=round(start/fps,6),end=round(end/fps,6),frame=start,
            transition=change,transitionMs=round(span*1000/fps),effects=effects,
            features=vector(med),motion=round(float(motion),5),freeze=bool(freeze),
            confidence=round(bound(delta[start]/(.03+np.median(delta[max(0,start-8):start+9]))/3),2) if start else 1.,
            curve=keys))
    return {**{k:v for k,v in scan.items() if k!='data'},'shots':shots,
            'flashes':[round(i/fps,5) for i in flashes]}
