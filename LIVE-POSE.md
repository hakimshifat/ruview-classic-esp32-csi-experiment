# What the live ESP32 stream shows

The first CSI transport worked: RuView received about 20 frames per second and
reported an active node. Its dashboard can use those signal measurements for
presence and motion views.

The tested live pose endpoint returned 17 named keypoints for each generated
candidate, but all keypoint confidences were `0.0`. The bundled renderer draws
keypoints only above its 0.1 confidence threshold. That is why the pose view
showed no skeleton and why repeated identifiers or overlapping confidence text
were not a reliable body or person count.

The server exposed no loadable models during this experiment. The current
single-node CSI path therefore did not yield a skeleton identifier or a
validated joint layout. A Pose Fusion display that uses webcam pose as its
ground truth is a different input path. It should not be read as proof that the
single-node CSI stream has recovered a skeleton.

Upstream documents the committed CSI-only pose weights as a first-cut whose
runtime returns zero-confidence keypoints. It also distinguishes model
benchmark results from live ESP32 pose accuracy.

References:

- [RuView model maturity and live pose notes](https://github.com/ruvnet/RuView#model-weights-whats-real-whats-not)
- [RuView live ESP32 and pose fusion notes](https://github.com/ruvnet/RuView#live-esp32-pipeline)
