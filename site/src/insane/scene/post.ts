// Post-processing: bloom, then one pass for chromatic aberration, barrel, hue, grain, scanlines, vignette, whiteout.
import * as THREE from "three";
import { EffectComposer } from "three/examples/jsm/postprocessing/EffectComposer.js";
import { RenderPass } from "three/examples/jsm/postprocessing/RenderPass.js";
import { UnrealBloomPass } from "three/examples/jsm/postprocessing/UnrealBloomPass.js";
import { ShaderPass } from "three/examples/jsm/postprocessing/ShaderPass.js";
import { OutputPass } from "three/examples/jsm/postprocessing/OutputPass.js";
import { CopyShader } from "three/examples/jsm/shaders/CopyShader.js";

const FinalShader = {
  uniforms: {
    tDiffuse: { value: null as THREE.Texture | null },
    uTime: { value: 0 },
    uRes: { value: new THREE.Vector2(1, 1) },
    uCA: { value: 0.003 },
    uBarrel: { value: 0.06 },
    uHue: { value: 0 },
    uSat: { value: 1 },
    uDim: { value: 0 },
    uGrain: { value: 0.06 },
    uScan: { value: 0.12 },
    uVig: { value: 0.9 },
    uWhite: { value: 0 },
    uPR: { value: 1 },
    uWhiteColor: { value: new THREE.Color(1, 1, 1) },
  },
  vertexShader: /* glsl */ `
    varying vec2 vUv;
    void main() { vUv = uv; gl_Position = vec4(position.xy, 0.0, 1.0); }
  `,
  fragmentShader: /* glsl */ `
    uniform sampler2D tDiffuse;
    uniform float uTime, uCA, uBarrel, uHue, uSat, uDim, uGrain, uScan, uVig, uWhite, uPR;
    uniform vec2 uRes;
    uniform vec3 uWhiteColor;
    varying vec2 vUv;
    // Hash without sin(): sin() of large arguments repeats in patterns on some GPUs.
    float hash(vec2 p) {
      vec3 p3 = fract(vec3(p.xyx) * 0.1031);
      p3 += dot(p3, p3.yzx + 33.33);
      return fract((p3.x + p3.y) * p3.z);
    }
    vec3 hueRotate(vec3 c, float a) {
      const vec3 k = vec3(0.57735);
      float ca = cos(a);
      return c * ca + cross(k, c) * sin(a) + k * dot(k, c) * (1.0 - ca);
    }
    void main() {
      vec2 c = vUv * 2.0 - 1.0;
      float r2 = dot(c, c);
      vec2 uv = (c * (1.0 + uBarrel * (r2 - 2.0) * 0.5)) * 0.5 + 0.5;
      // Aberration grows with the fourth power of the radius: thin lines keep one colour except toward the corners.
      vec2 d = (uv - 0.5) * uCA * r2 * r2 * 0.5;
      vec3 col;
      col.r = texture2D(tDiffuse, uv + d).r;
      col.g = texture2D(tDiffuse, uv).g;
      col.b = texture2D(tDiffuse, uv - d).b;
      if (uHue != 0.0) col = max(hueRotate(col, uHue), 0.0);
      float l = dot(col, vec3(0.299, 0.587, 0.114));
      col = mix(vec3(l), col, uSat);
      col *= 1.0 - uDim;
      // Scanlines every 3 CSS pixels, whatever the pixel ratio.
      float scan = 0.5 + 0.5 * sin(gl_FragCoord.y / uPR * 2.0944);
      col *= 1.0 - uScan * scan;
      // Grain: strongest in the mid-tones, light in black and in highlights.
      float g = hash(gl_FragCoord.xy + floor(fract(uTime * 7.13) * 911.0) * vec2(17.0, 31.0)) - 0.5;
      col += g * uGrain * (0.35 + 2.6 * l * (1.0 - l));
      float vig = smoothstep(1.55, 0.35, length(c * vec2(0.92, 1.0)));
      col *= mix(1.0, vig, uVig);
      col = mix(max(col, 0.0), uWhiteColor, clamp(uWhite, 0.0, 1.0));
      gl_FragColor = vec4(col, 1.0);
    }
  `,
};

/** Renders the scene into its own target instead of the composer's buffer. */
class TargetRenderPass extends RenderPass {
  constructor(
    scene: THREE.Scene,
    camera: THREE.Camera,
    readonly target: THREE.WebGLRenderTarget,
  ) {
    super(scene, camera);
  }

  override render(
    renderer: THREE.WebGLRenderer,
    writeBuffer: THREE.WebGLRenderTarget,
    _readBuffer: THREE.WebGLRenderTarget,
    deltaTime: number,
    maskActive: boolean,
  ) {
    super.render(renderer, writeBuffer, this.target, deltaTime, maskActive);
  }
}

export type FinalUniforms = typeof FinalShader.uniforms;

export interface Post {
  composer: EffectComposer;
  bloom: UnrealBloomPass;
  final: FinalUniforms;
  /** Tone-mapping exposure for the composed frame; the renderer's own setting stays as it is for direct renders. */
  exposure: number;
  setSize(w: number, h: number): void;
  render(): void;
  dispose(): void;
}

export function createPost(renderer: THREE.WebGLRenderer, scene: THREE.Scene, camera: THREE.Camera): Post {
  const size = renderer.getSize(new THREE.Vector2());
  const pr = renderer.getPixelRatio();
  // The renderer runs without antialiasing. At a pixel ratio under 1.25 the scene renders into its own 4x
  // multisampled target and a copy hands the resolved frame to the composer: text lives in textures, so MSAA smooths
  // edges without softening it. At higher ratios the steps are too small to see and MSAA's memory isn't worth it.
  // The samples go when adapt() lowers the ratio on a slow machine.
  const msaa =
    pr < 1.25 ? new THREE.WebGLRenderTarget(size.x * pr, size.y * pr, { type: THREE.HalfFloatType, samples: 4 }) : null;
  const buffer = new THREE.WebGLRenderTarget(size.x * pr, size.y * pr, { type: THREE.HalfFloatType, depthBuffer: false });
  const composer = new EffectComposer(renderer, buffer);
  // Without MSAA the scene renders into the read buffer, renderTarget2: the frame's two swaps (output, final) bring it
  // back there every frame. The write buffer only takes full-screen passes, so only the read buffer needs depth.
  composer.renderTarget2.depthBuffer = !msaa;
  let resolve: ShaderPass | null = null;
  if (msaa) {
    composer.addPass(new TargetRenderPass(scene, camera, msaa));
    resolve = new ShaderPass(CopyShader, "none");
    resolve.uniforms.tDiffuse.value = msaa.texture;
    resolve.material.blending = THREE.NoBlending;
    composer.addPass(resolve);
  } else composer.addPass(new RenderPass(scene, camera));
  const bloom = new UnrealBloomPass(new THREE.Vector2(size.x, size.y), 1.0, 0.6, 0.7);
  // A soft knee, so surfaces near the threshold fade into the bloom instead of switching on.
  (bloom.highPassUniforms as Record<string, THREE.IUniform>).smoothWidth.value = 0.3;
  // A NaN or infinite pixel would spread through the blur into blocks that tone mapping turns black, up to the whole
  // screen (seen on macOS). The bloom takes only finite values; the pixel itself stays one pixel.
  const highPass = bloom.materialHighPassFilter;
  highPass.fragmentShader = highPass.fragmentShader.replace(
    "vec4 texel = texture2D( tDiffuse, vUv );",
    `vec4 texel = texture2D( tDiffuse, vUv );
    texel = mix( vec4( 0.0 ), texel, lessThan( abs( texel ), vec4( 6e4 ) ) );`,
  );
  highPass.needsUpdate = true;
  composer.addPass(bloom);
  const output = new OutputPass();
  composer.addPass(output);
  const finalPass = new ShaderPass(FinalShader);
  composer.addPass(finalPass);
  const final = finalPass.uniforms as unknown as FinalUniforms;
  const post: Post = {
    composer,
    bloom,
    final,
    exposure: renderer.toneMappingExposure,
    setSize(w, h) {
      composer.setPixelRatio(renderer.getPixelRatio());
      composer.setSize(w, h);
      if (msaa) {
        const samples = renderer.getPixelRatio() === pr ? 4 : 0;
        if (samples !== msaa.samples) {
          msaa.dispose();
          msaa.samples = samples;
        }
        msaa.setSize(w * renderer.getPixelRatio(), h * renderer.getPixelRatio());
      }
      final.uRes.value.set(w * renderer.getPixelRatio(), h * renderer.getPixelRatio());
      final.uPR.value = renderer.getPixelRatio();
    },
    render() {
      const keep = renderer.toneMappingExposure;
      renderer.toneMappingExposure = post.exposure;
      composer.render();
      renderer.toneMappingExposure = keep;
    },
    dispose() {
      composer.dispose();
      msaa?.dispose();
      resolve?.dispose();
      bloom.dispose();
      highPass.dispose(); // UnrealBloomPass.dispose() leaves it
      output.dispose();
      finalPass.dispose();
    },
  };
  return post;
}
