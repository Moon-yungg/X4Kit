// The recorder's data: what the camera saw, and the curves made of it

export type Mix = Record<string, number>;       // shape kind (mapping.ts) -> 0 to 1
export type Turn = [number, number, number, number];  // x y z w; x to the person's left, y up, z towards the viewer

export interface Frame {
  time: number;             // seconds from the start of the recording
  face: Float32Array;       // where the chosen points stand (features.ts placed())
  scores: Float32Array;     // the 52 ARKit values in the order of arkit.ts
  turn: Turn;               // the head against the camera
}
export interface Take {
  frames: Frame[];
  duration: number;
}
