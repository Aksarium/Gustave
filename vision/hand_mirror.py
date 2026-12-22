import cv2
from cvzone.HandTrackingModule import HandDetector
import requests
import os
import time
import math
from concurrent.futures import ThreadPoolExecutor

ESP32_IP = os.environ.get("GUSTAVE_IP", "192.168.1.10")
COOLDOWN = 0.3
WAVE_DURATION = 4.0

CONNECTIONS = [(0,1),(1,2),(2,3),(3,4),(0,5),(5,6),(6,7),(7,8),
               (0,9),(9,10),(10,11),(11,12),(0,13),(13,14),(14,15),(15,16),
               (0,17),(17,18),(18,19),(19,20),(5,9),(9,13),(13,17)]

GESTURE_MAP = {}
for t in (0, 1):
    for i in (0, 1):
        for m in (0, 1):
            for r in (0, 1):
                for p in (0, 1):
                    key = (t, i, m, r, p)
                    if key == (0,0,0,0,0):
                        GESTURE_MAP[key] = ("Fist", "/fist")
                    elif key == (1,1,1,1,1):
                        GESTURE_MAP[key] = ("Open", "/open")
                    elif key == (0,1,0,0,0):
                        GESTURE_MAP[key] = ("Point", "/point")
                    elif key == (0,1,1,0,0):
                        GESTURE_MAP[key] = ("Peace", "/peace")
                    elif key == (1,1,0,0,1):
                        GESTURE_MAP[key] = ("Rock", "/rock")
                    elif key == (0,0,1,0,0):
                        GESTURE_MAP[key] = ("Bird", "/bird")
                    else:
                        n = (t << 4) | (i << 3) | (m << 2) | (r << 1) | p
                        GESTURE_MAP[key] = (f"Pose{n}", f"/pose?b={t}{i}{m}{r}{p}")

tilt_data = {"last_val": None, "last_dir": 0, "count": 0, "reset_time": 0}
TILT_MIN_MOVE = 0.15; TILT_DIRS_NEED = 3; TILT_TIMEOUT = 2.0

hold_name = None; sent = ""; cooldown_until = 0
last_thumb = 0; hand_gone = False
wave_busy = False; wave_busy_until = 0
paused = False; hands_shown = False

executor = ThreadPoolExecutor(max_workers=4)

detector = HandDetector(maxHands=2, detectionCon=0.5)
cap = cv2.VideoCapture(0, cv2.CAP_DSHOW)
cap.set(cv2.CAP_PROP_FRAME_WIDTH, 320)
cap.set(cv2.CAP_PROP_FRAME_HEIGHT, 240)
cap.set(cv2.CAP_PROP_FPS, 60)

cv2.namedWindow("Gesture - ESC to quit", cv2.WINDOW_NORMAL)
cv2.resizeWindow("Gesture - ESC to quit", 640, 480)
print("Running. ESC or Ctrl+C to stop.")

def get_fingers(hand, prev_thumb):
    f = detector.fingersUp(hand)
    lm = hand["lmList"]
    d = math.dist(lm[4][:2], lm[5][:2])
    hs = math.dist(lm[0][:2], lm[9][:2])
    r = d / max(hs, 1)
    if prev_thumb == 0:
        f[0] = 1 if r > 0.35 else 0
    else:
        f[0] = 0 if r < 0.25 else 1
    return f, f[0]

def draw_hand(img, lm):
    pts = [(int(p[0]), int(p[1])) for p in lm]
    for i, j in CONNECTIONS:
        cv2.line(img, pts[i], pts[j], (100, 200, 255), 2)
    for p in pts:
        cv2.circle(img, p, 4, (255, 100, 100), -1)

def calc_tilt(lm):
    wrist = lm[0][:2]
    mcp = lm[9][:2]
    dx = mcp[0] - wrist[0]
    dy = mcp[1] - wrist[1]
    return dx / max(math.hypot(dx, dy), 1)

def detect_tilt(lm, now):
    d = tilt_data
    val = calc_tilt(lm)
    if d["last_val"] is None:
        d["last_val"] = val; d["reset_time"] = now; return False
    if now - d["reset_time"] > TILT_TIMEOUT:
        d["count"] = 0; d["last_dir"] = 0; d["last_val"] = val; d["reset_time"] = now; return False
    diff = val - d["last_val"]
    if abs(diff) >= TILT_MIN_MOVE:
        dir = 1 if diff > 0 else -1
        if dir != d["last_dir"]: d["count"] += 1; d["last_dir"] = dir
        d["last_val"] = val
    if d["count"] >= TILT_DIRS_NEED:
        d["count"] = 0; d["last_dir"] = 0; d["last_val"] = None; return True
    return False

def send(url):
    try: requests.get(f"http://{ESP32_IP}{url}", timeout=0.1)
    except: pass

try:
    send("/telegram")
    while cap.isOpened():
        ret, frame = cap.read()
        if not ret: continue
        hands, _ = detector.findHands(frame, draw=False)
        now = time.time()

        if wave_busy:
            if now > wave_busy_until:
                wave_busy = False; hold_name = None; sent = ""
            else:
                cv2.putText(frame, "Waving...", (10, 30), cv2.FONT_HERSHEY_SIMPLEX, 1.0, (0,255,0), 2)
                cv2.imshow("Gesture - ESC to quit", frame)
                if cv2.waitKey(1) == 27: break
                continue

        if hands and len(hands) == 2:
            if not hands_shown:
                hands_shown = True; paused = not paused
                if paused:
                    wave_busy = True; wave_busy_until = now + WAVE_DURATION
                    executor.submit(send, "/wave")
                    print("Pause wave")
                else:
                    print("RESUMED")
            if paused:
                cv2.putText(frame, "PAUSED", (10, 30), cv2.FONT_HERSHEY_SIMPLEX, 1.0, (0,0,255), 2)
                cv2.imshow("Gesture - ESC to quit", frame)
                if cv2.waitKey(1) == 27: break
                continue
        elif hands_shown:
            hands_shown = False; hand_gone = False

        if paused:
            cv2.putText(frame, "PAUSED", (10, 30), cv2.FONT_HERSHEY_SIMPLEX, 1.0, (0,0,255), 2)
        elif hands:
            hand_gone = False
            lm = hands[0]["lmList"]; draw_hand(frame, lm)
            fingers, last_thumb = get_fingers(hands[0], last_thumb)
            key = tuple(fingers)

            if key in GESTURE_MAP:
                name, url = GESTURE_MAP[key]

                if name == "Open":
                    if detect_tilt(lm, now) and now >= cooldown_until:
                        wave_busy = True; wave_busy_until = now + WAVE_DURATION
                        sent = "Wave"; cooldown_until = now + COOLDOWN
                        executor.submit(send, "/wave")
                        print("Wave!")
                        cv2.putText(frame, "Wave!", (10, 30), cv2.FONT_HERSHEY_SIMPLEX, 1.0, (0,255,0), 2)
                        cv2.imshow("Gesture - ESC to quit", frame)
                        if cv2.waitKey(1) == 27: break
                        continue

                if name == hold_name:
                    if now >= cooldown_until and name != sent:
                        sent = name; cooldown_until = now + COOLDOWN; executor.submit(send, url); print(f"Gesture: {name}")
                        cv2.putText(frame, name, (10, 30), cv2.FONT_HERSHEY_SIMPLEX, 1.0, (0,255,0), 2)
                    else:
                        cv2.putText(frame, name, (10, 30), cv2.FONT_HERSHEY_SIMPLEX, 1.0 if name == sent else 0.7, (0,255,0) if name == sent else (0,255,255), 2)
                else:
                    hold_name = name
                    cv2.putText(frame, f"Hold {name}", (10, 30), cv2.FONT_HERSHEY_SIMPLEX, 0.7, (0,255,255), 2)
            else:
                hold_name = None; sent = ""
                states = "  ".join(f"{['Thumb','Index','Middle','Ring','Pinky'][i]}:{'O' if fingers[i] else 'C'}" for i in range(5))
                cv2.putText(frame, states, (10, 30), cv2.FONT_HERSHEY_SIMPLEX, 0.55, (0,255,0), 2)
        else:
            if not hand_gone:
                hand_gone = True; executor.submit(send, "/open")
            hold_name = None; sent = ""; last_thumb = 0; wave_busy = False

        cv2.imshow("Gesture - ESC to quit", frame)
        if cv2.waitKey(1) == 27: break

except: pass
send("/telegram")
executor.shutdown(wait=False); cap.release(); cv2.destroyAllWindows()
