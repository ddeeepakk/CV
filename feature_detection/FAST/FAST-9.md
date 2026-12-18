# FAST-9 Corner Detection: Concept, Implementation, and Debugging Notes

> **Scope:** Learning-oriented notes for my CV repository, based on our FAST discussion. The goal is algorithm awareness from a **firmware / hardware-integration** perspective, not an optimized detector implementation.
>
> **Status:** Baseline C implementation committed for future exploration. Detection and output quality are **not yet resolved**. Do not treat the current keypoint list as ground truth.

## 1. What FAST does

**FAST = Features from Accelerated Segment Test.** It detects candidate corners/keypoints in an image by comparing the intensity of a center pixel against a fixed ring of neighboring pixels.

- **Input:** Typically an 8-bit grayscale image, width, height, stride, and intensity threshold `t`.
- **Detection output:** Candidate locations `(x, y)`; a separate score is useful for ranking and NMS.
- **Not a descriptor:** FAST does **not** describe the image patch or directly match features between frames.
- **Related methods:** Harris Corner Detector (HCD) uses a gradient-derived corner response; Shi-Tomasi (STM) uses the smaller eigenvalue of the structure tensor. Neither produces descriptors by itself.
- **Matching:** Keeping or matching points across images needs additional processing, such as a descriptor and matcher, or another tracking method. ORB combines FAST-based keypoint detection with oriented BRIEF descriptors.

## 2. The “circle” is actually a set of image-grid pixels

Image pixels are stored as rows and columns, **not as a literal circle**. For a candidate center at `(x, y)`, FAST samples these 16 fixed offsets in clockwise order (where `x` increases rightward and `y` downward):

| Ring index | `(dx, dy)` | Ring index | `(dx, dy)` |
|---:|:---:|---:|:---:|
| 1 | `(0,-3)` | 9 | `(0,3)` |
| 2 | `(1,-3)` | 10 | `(-1,3)` |
| 3 | `(2,-2)` | 11 | `(-2,2)` |
| 4 | `(3,-1)` | 12 | `(-3,1)` |
| 5 | `(3,0)` | 13 | `(-3,0)` |
| 6 | `(3,1)` | 14 | `(-3,-1)` |
| 7 | `(2,2)` | 15 | `(-2,-2)` |
| 8 | `(1,3)` | 16 | `(-1,-3)` |

A 7×7 neighborhood suffices for the ring. The unselected grid pixels still exist but do not participate in this particular FAST segment test.

For a packed grayscale buffer with stride `S`, the sample address is `image[(y + dy) * S + (x + dx)]`.

### Border handling

The ring extends up to three pixels in each direction. The straightforward baseline skips center candidates inside the outer **three-pixel border**. For a 640×480 image, valid centers are `x = 3..636`, `y = 3..476`. Border pixels can still serve as ring neighbors of valid centers.

## 3. FAST-9 segment test

Let center intensity be `Iₚ` and threshold `t`.

A candidate passes FAST-9 if **some circular run of nine consecutive samples** are either:

- **All brighter:** `Iᵢ > Iₚ + t`, or
- **All darker:** `Iᵢ < Iₚ - t`.

All nine must satisfy the **same** comparison. Nine qualifying samples in scattered positions are not enough. Runs can wrap from index 16 back to index 1, for example `13,14,15,16,1,2,3,4,5`.

### Numerical detection example

- Center `Iₚ = 100`, threshold `t = 20`.
- Nine successive samples: `145, 150, 140, 135, 155, 148, 142, 138, 152`.
- Their brighter differences are `45, 50, 40, 35, 55, 48, 42, 38, 52`.
- Each difference exceeds 20, so that nine-pixel run passes.

**Important:** A corner *score* is not the center pixel's intensity. NMS changes the *keypoint list*, not the original image pixel value.

## 4. Corner score: how strong is the segment?

One intuitive FAST score is the strongest minimum contrast over all possible nine-pixel runs, treating bright and dark runs separately.

For each starting index `s` (all 16 starts):

- Bright-run strength: `min(Iᵢ - Iₚ)` over its nine samples.
- Dark-run strength: `min(Iₚ - Iᵢ)` over its nine samples.
- Candidate score: maximum of these strengths and zero across all runs.

For the nine sample values above, the bright-run strength is **35**. If no other run is stronger, the overall score is 35. With a **strict** `difference > threshold` test, integer threshold 34 passes and 35 fails; the raw minimum contrast is still 35. Implementations can use somewhat different score conventions, so keep this distinction explicit.

Only write a positive score to the score map if it exceeds the chosen detection threshold.

## 5. NMS and keypoint selection

**NMS (non-maximum suppression)** attempts to keep stronger detections from a local neighborhood, commonly 3×3 in our baseline. It compares **corner scores**, not grayscale intensities.

- Harris NMS compares Harris response values.
- Shi-Tomasi NMS compares minimum-eigenvalue scores.
- FAST NMS compares its segment-test corner scores.

Two conditions we tried have different behavior:

- Suppress current pixel if neighbor `>=` current score: **equal-score adjacent candidates may suppress one another**, even yielding no retained points on a plateau.
- Suppress only if neighbor `>` current score: **ties survive**, leaving neighboring duplicate-looking points.

A consistent tie-breaking rule, or more deliberate handling of equal-score plateaus, deserves investigation when we revisit this. Tie-breaking does not by itself prove every remaining point is a meaningful geometric corner.

### Why arbitrary distance filtering is not a quality fix

We considered STM-style **sort by descending score, then apply `is_far_enough()`** (say, 10 pixels). This can regulate spatial density, but **two genuine corners may be within 10 pixels**: forcibly removing one loses valid detail. It is an *optional application-specific selection policy*, **not** a correction for problematic FAST scores or NMS.

The eventual output density should be chosen according to the downstream task, not simply to make a test image look cleaner.

## 6. Early rejection and why FAST is fast

A common quick rejection test inspects ring positions **1, 5, 9, 13** before examining the full ring. For a FAST-9 corner, at least two of these four positions must be brighter than `Iₚ + t` **or** at least two must be darker than `Iₚ - t`. If neither is true, a valid nine-sample arc is impossible, so reject that *candidate center pixel* immediately.

Example: `Iₚ = 100`, `t = 20`, four sample intensities `105, 150, 110, 95`. Only one is brighter than 120; none is darker than 80. The pixel fails the necessary condition, so full testing is unnecessary.

**Crucial separation:** Early rejection cuts computation; it does **not** improve feature quality or change the set of candidates passing an otherwise identical FAST-9 test. The **395 candidate points** observed without NMS would remain 395 under a correct early-rejection optimization.

FAST can be computationally attractive because its core detector relies on intensity comparisons and an arc test rather than gradients, structure tensors, or eigenvalue calculations. Practical speed depends on implementation and workload. Our deliberately exhaustive teaching implementation is **not representative of optimized FAST throughput**.

## 7. C proof of concept

1. Read 8-bit grayscale **PGM P5** image.
2. For candidate pixels excluding the three-pixel border, read the 16 ring samples.
3. Check all 16 possible starting positions for nine-sample bright/dark arc strengths.
4. Produce thresholded corner scores.
5. Apply local 3×3 NMS.
6. Output keypoints `(x, y, score)`.
7. Convert grayscale to RGB and draw **red crosses** at candidate coordinates.
8. Save a **PPM P6** image (PGM cannot show red).

**Complexity:** `O(W × H)` time because each candidate inspects a fixed number of samples/arcs, and `O(W × H)` additional space for a full-size score map. Constants in the naive version are relatively high.

## 8. Actual experiments, output, and unresolved behavior

In a basic synthetic-shapes image, we observed red crosses near outlines and corners. The image contained a checkerboard, square/rectangular shapes, a diamond, triangle, circle, and bars. The checkerboard and some bar endpoints showed **clusters of nearby red crosses**. Some simple shapes yielded plausible vertex locations.

The following counts were reported during debugging:

| Configuration / observation | Keypoints |
|---|---:|
| NMS filtering bypassed | **395** |
| NMS suppresses neighbor ties (`>=`) | **0** |
| NMS allows equal-score ties (`>`) | **341** |
| Earlier result on the image, with potentially different code/settings | **62** |

Do **not** assume the earlier 62 is directly comparable until threshold and implementation settings are controlled. The counts nevertheless strongly motivate inspecting repeated scores and the behavior of NMS around local score plateaus.

**What we have / have not established:**

- The segment test can produce many candidates on the test image.
- NMS tie behavior has a disproportionate impact on retained numbers.
- The exact reason for the unsatisfactory distribution of output crosses is **not yet diagnosed**.
- We have **not established** that typical FAST implementations generally give such output, nor that our implementation is equivalent to a reference implementation.
- Sorting plus arbitrary minimum distance might make the result sparser, but can suppress genuine nearby corners; it is not our chosen fix.

### Recommended checks for a future revisit

1. Freeze one input image and one threshold; save build/version details and counts before/after NMS.
2. Dump local FAST score values around a crowded checkerboard corner; check ties and score plateaus.
3. Verify the circular offsets, wraparound, threshold strictness and both bright/dark computations against a small hand-checked neighborhood.
4. Implement a clearly specified NMS tie policy and compare its output with the raw candidate score map.
5. Compare against a reference FAST-9 implementation on the same image and settings before blaming the algorithm itself.
6. Judge output by the downstream application (e.g. feature matching/repeatability), not raw point count alone.

## 9. Takeaways to retain

- FAST-9 searches for **nine consecutive bright or dark samples on a sixteen-location ring** around each candidate pixel.
- The circle consists of **fixed offsets on a row/column grid**; outer three pixel rows/columns are skipped as candidate centers in our baseline.
- FAST detects keypoints; **it does not produce descriptors**.
- Scores quantify segment contrast; **NMS must be handled carefully when scores tie**.
- A minimum-distance rule is a **downstream density control**, not proof of correctness.
- **Early rejection improves processing speed, not keypoint quality.**
- Our proof of concept gives a useful understanding of the dataflow, but its current noisy output remains an **open debugging item**.
