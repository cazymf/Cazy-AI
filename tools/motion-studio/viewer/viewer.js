import * as THREE from "three";
import { GLTFLoader } from "./vendor/examples/jsm/loaders/GLTFLoader.js";
import { OrbitControls } from "./vendor/examples/jsm/controls/OrbitControls.js";

const message = document.querySelector("#message");
const reset = document.querySelector("#reset");
const bridge = window.chrome.webview;
const report = (value) => bridge.postMessage(value);
const path = new URLSearchParams(location.search).get("scene");
let seconds = 0;
let speed = 0;
let received = performance.now();
bridge.addEventListener("message", ({ data }) => {
    seconds = data.ms / 1000;
    speed = data.playing ? 1 : 0;
    received = performance.now();
});

async function showScene() {
    if (!/^\/[\da-f-]+\/[\da-f-]+\/Scene\.glb$/.test(path)) throw new Error("Invalid scene path.");
    const renderer = new THREE.WebGLRenderer({ antialias: true });
    renderer.setClearColor(0x161b26);
    renderer.setPixelRatio(Math.min(devicePixelRatio, 2));
    document.body.append(renderer.domElement);
    const scene = new THREE.Scene();
    const camera = new THREE.PerspectiveCamera(43, 1, .025, 1000);
    const controls = new OrbitControls(camera, renderer.domElement);
    controls.enableDamping = true;
    scene.add(new THREE.HemisphereLight(0xe8f0ff, 0x58435b, 2.2));
    const keyLight = new THREE.DirectionalLight(0xffeed9, 2.4);
    keyLight.position.set(3, 5, 4);
    scene.add(keyLight);
    scene.add(new THREE.GridHelper(40, 80, 0x60728a, 0x303b4c));

    const gltf = await new GLTFLoader().loadAsync(path);
    if (!gltf.animations.length) throw new Error("The scene has no animation.");
    scene.add(gltf.scene);
    const bounds = new THREE.Box3().setFromObject(gltf.scene);
    const center = bounds.getCenter(new THREE.Vector3());
    const span = Math.max(2, bounds.getSize(new THREE.Vector3()).length());
    const resetCamera = () => {
        controls.target.copy(center);
        camera.position.copy(center).add(new THREE.Vector3(0, span * .16, span * 1.65));
        controls.update();
    };
    resetCamera();
    reset.addEventListener("click", resetCamera);
    reset.hidden = false;
    message.textContent = "Drag to orbit · Scroll to zoom";
    const mixer = new THREE.AnimationMixer(gltf.scene);
    const clips = gltf.animations.map(clip => {
        const action = mixer.clipAction(clip);
        action.setLoop(THREE.LoopOnce, 1).play();
        return action;
    });
    const duration = Math.max(...gltf.animations.map(clip => clip.duration));

    const resize = () => {
        renderer.setSize(innerWidth, innerHeight);
        camera.aspect = innerWidth / Math.max(1, innerHeight);
        camera.updateProjectionMatrix();
    };
    resize();
    window.addEventListener("resize", resize);
    renderer.setAnimationLoop((now) => {
        const time = THREE.MathUtils.clamp(seconds + speed * Math.min(.38, (now - received) / 1000), 0, duration);
        for (const action of clips) {
            action.paused = false;
            action.enabled = true;
        }
        mixer.setTime(Math.min(time, Math.max(0, duration - .0001)));
        controls.update();
        renderer.render(scene, camera);
    });
    report("ready");
}
showScene().catch(error => {
    message.textContent = "Interactive preview unavailable. Open Blender or use rendered review.";
    report("error:" + error.message);
});
