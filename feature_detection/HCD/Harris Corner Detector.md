# Harris Corner Detector (HCD)

**Computer Vision Study Notes | Phase 1: Fundamentals**  
**Scope:** Intuition, Sobel gradients, structure tensor, eigenvalues, Harris response, thresholding, NMS, C implementation, and common keypoint visualization.

> **Purpose:** A structured summary of our discussion, including the specific questions raised and their answers. No numerical worked examples are included.

---

## 1. What is Harris Corner Detector?

Harris Corner Detector (HCD) is a classical computer-vision algorithm for detecting **corners / distinctive interest points** in an image. Its fundamental idea is that a local image patch around a corner exhibits significant intensity changes in **more than one direction**.

- **Flat region:** Little intensity change in any direction.
- **Edge:** Strong intensity change predominantly in one direction.
- **Corner:** Strong intensity change along two independent directions.

The decision is based on a **pixel neighborhood**, not solely on one pixel's intensity.

## 2. Image gradients: `Ix` and `Iy`

For image intensity `I(x, y)`:

- `Ix = ∂I/∂x`: horizontal intensity gradient.
- `Iy = ∂I/∂y`: vertical intensity gradient.

These are computed at pixels across the image to build two **gradient maps**.

### Question: How is `Ix` derived?

A simple approach is the central difference:

`Ix(x,y) ≈ [I(x+1,y) − I(x−1,y)] / 2`

In our C implementation, we use a **3×3 Sobel operator** instead. Its horizontal kernel is:

```text
Gx = [ -1   0   1 ]
     [ -2   0   2 ]
     [ -1   0   1 ]
```

The vertical kernel is:

```text
Gy = [ -1  -2  -1 ]
     [  0   0   0 ]
     [  1   2   1 ]
```

For each valid pixel location:

1. Center the 3×3 Sobel kernel on the pixel.
2. Multiply the nine image intensities in that neighborhood by their matching kernel weights.
3. Sum the products.
4. Store the result as the gradient at the **center location**.
5. Repeat at the next image location; use `Gy` similarly for `Iy`.

Formally, for our kernel convention:

`Ix(x,y) = Σ(i=-1..1) Σ(j=-1..1) I(x+j, y+i) · Gx(i,j)`

This operation slides over the image. Without padding or a border policy, the 3×3 Sobel neighborhood is not fully available on boundary pixels.

### Question: Are all nine pixels multiplied by the 3×3 kernel, and is one gradient stored at that location?

**Yes.** Each centered 3×3 neighborhood gives **one `Ix` value** (and likewise one `Iy` value) associated with its **center pixel**. The kernel moves across the image to populate the gradient maps. It does **not** produce nine gradient outputs from one placement of the kernel.

### Question: Is storing the output in `Ix[y][x]` correct?

**Yes**, for a 2D C array because C indexing is **`[row][column]`**:

- `x` is the column / horizontal location.
- `y` is the row / vertical location.

```c
Ix[y][x] = sobel_x_result;
Iy[y][x] = sobel_y_result;
```

In our baseline implementation, the images are stored as **flat (1D), row-major arrays**, so the actual indexing is:

```c
Ix[y * width + x] = sobel_x_result;
Iy[y * width + x] = sobel_y_result;
```

**Notation distinction:** Mathematics commonly uses `Ix(x,y)`; C array indexing commonly uses `Ix[y][x]`.

---

## 3. Structure tensor

The structure tensor summarizes **local gradient variation**, using the already-computed gradient maps:

```text
        [ Sxx   Sxy ]
M   =   [           ]
        [ Sxy   Syy ]
```

Its components are summed over a selected local window (optionally with spatial weights):

- `Sxx = Σ Ix²`
- `Syy = Σ Iy²`
- `Sxy = Σ (Ix · Iy)`

### Question: What exactly does `Sxx = Σ Ix²` mean?

1. Choose a neighborhood around the current pixel.
2. Look up **each pixel's horizontal gradient `Ix`** from the gradient map.
3. Square each gradient.
4. Add all squared gradient values in that neighborhood.

Thus `Sxx` reflects the **aggregate horizontal gradient energy / intensity variation** in that neighborhood. `Syy` is the corresponding vertical quantity. `Sxy` captures the joint alignment / correlation of horizontal and vertical gradients.

### Critical distinction: two separate neighborhood operations

1. **Sobel:** Image intensities → per-pixel `Ix` and `Iy` gradient maps.
2. **Structure tensor:** Local neighborhoods in those gradient maps → `Sxx`, `Syy`, and `Sxy` at each valid pixel.

Our basic implementation uses a 3×3 window for each of these **separate** stages; more general implementations may use Gaussian-weighted neighborhoods for tensor aggregation.

### Question: Are `Sxx`, `Syy`, and `Sxy` matrices or single values?

**At any one pixel `(x,y)`, all three are individual scalar (summation) values, not matrices.** The three numbers form **one 2×2 structure tensor** for that pixel:

```text
M(x,y) = [ Sxx(x,y)   Sxy(x,y) ]
         [ Sxy(x,y)   Syy(x,y) ]
```

Each pixel has its *own* three sums and therefore its *own* tensor and Harris response. If we store these values across the whole image, `Sxx_map`, `Syy_map`, and `Sxy_map` would each be a 2D image-sized array. **Our baseline C code does not allocate these three maps**: it uses local `float sxx`, `syy`, and `sxy` accumulators for the current pixel, calculates one `R`, stores it in the response map, and moves to the next pixel.

**In short:** one pixel → three scalar sums → one 2×2 tensor → one response value.

### Question: Aren't we adding the same gradient values again at neighboring pixels?

**Yes, intentionally.** The windows overlap, so a gradient value can contribute to multiple **different pixels'** tensors. It is not added multiple times by mistake within the same tensor.

The baseline recalculates overlapping local sums to remain clear and simple. For a faster implementation, precompute `Ix²`, `Iy²`, and `IxIy` product maps and use sliding-window sums: when a window shifts horizontally, subtract the contribution of the outgoing column and add that of the incoming column. This reduces redundant calculations without changing the tensor's meaning.

---

## 4. Eigenvalues and the ellipse interpretation

The symmetric 2×2 structure tensor has two nonnegative eigenvalues:

`λ1, λ2`

- **Eigenvectors:** The two principal directions of local intensity variation.
- **Eigenvalues:** The strengths of variation in those principal directions.

### Question: Are `λ1` and `λ2` the major/minor focal points of an ellipse?

**No.** They are eigenvalues, **not focal points**. The eigenvectors establish its principal directions; the eigenvalues control the quadratic form and therefore relate to its axis scaling. Actual ellipse semiaxis lengths depend on how the ellipse is defined. For a fixed level set `dᵀMd = c` with positive eigenvalues, semiaxis lengths are proportional to `1/√λ`.

Local interpretation:

- **Flat:** Both eigenvalues small.
- **Edge:** One eigenvalue large, the other small.
- **Corner:** Both eigenvalues large.

This provides a basis for distinguishing corners from edges and flat regions.

## 5. Harris response

Harris avoids explicitly computing the two eigenvalues at each pixel by using the matrix **determinant** and **trace**:

`R = det(M) − k · trace(M)²`

where:

- `det(M) = Sxx · Syy − Sxy² = λ1 · λ2`
- `trace(M) = Sxx + Syy = λ1 + λ2`
- Typical baseline choice: `k = 0.04`

Equivalently:

`R = λ1 · λ2 − k · (λ1 + λ2)²`

Interpretation:

- **Significantly positive:** Corner candidate.
- **Significantly negative:** Typically edge-like.
- **Near zero:** Flat / weak response, or a borderline case; the sign alone is not a universal classification rule.

We introduced this equation but **have not yet derived why Harris chose this particular form**.

## 6. Thresholding

After computing `R` for every valid pixel, retain strong positive responses. Our baseline uses a relative threshold:

`T = 0.01 · Rmax`

Keep a candidate when:

`R(x,y) > T`

Here `Rmax` is the maximum positive Harris response in the image. This threshold is tunable; image content and gradient scaling affect the response magnitude.

## 7. Non-maximum suppression (NMS)

Nearby pixels can respond strongly to the same corner. NMS reduces redundant detections:

1. Inspect a candidate's local response neighborhood.
2. Compare its response with neighboring responses.
3. Keep only locally strongest candidates.

Our baseline uses **3×3 NMS** and deterministic tie handling among equal responses.

---

## 8. Output: common keypoint representation

The detector returns locations and response strengths:

```c
typedef struct {
    int x;
    int y;
    float response;
} Keypoint;
```

- `x`, `y`: Corner coordinates.
- `response`: Harris response / corner strength.

This is reusable for **Harris, Shi-Tomasi, and FAST**. For SIFT/ORB, we can extend the representation with scale, orientation, and descriptors as needed.

## 9. Common feature visualization

### Your design suggestion: Keep feature marking common across detectors

**Agreed.** Keypoint detection and drawing should be **separate modules**. A reusable output function accepts the original image and the keypoint array and saves a marked view:

```c
int save_marked_ppm(
    const char *filename,
    const uint8_t *gray,
    int width,
    int height,
    const Keypoint *points,
    int count);
```

Responsibilities:

1. Receive a grayscale image and detected keypoints.
2. Convert grayscale to RGB.
3. Draw a red cross at each keypoint coordinate.
4. Save the resulting image as RGB **PPM (P6)**.

Put this in a shared `feature_common.h` / `feature_common.c` utility so Harris, Shi-Tomasi, and FAST can all reuse it. A future `draw_feature_matches(...)` utility can visualize correspondences between two images.

## 10. Complete processing pipeline

1. Read an 8-bit grayscale image.
2. Calculate `Ix` with Sobel X.
3. Calculate `Iy` with Sobel Y.
4. Form the local gradient products: `Ix²`, `Iy²`, `IxIy`.
5. Aggregate these products over a neighborhood to obtain `Sxx`, `Syy`, `Sxy`.
6. Assemble the structure tensor `M`.
7. Compute `R = det(M) − k·trace(M)²`.
8. Apply a positive response threshold.
9. Apply local non-maximum suppression.
10. Store remaining positions and scores in `Keypoint` entries.
11. Draw the detected points on a copy of the input and save the visualization.

## 11. Baseline C implementation breakdown

| Stage | C function |
|---|---|
| Load binary PGM input | `read_pgm()` |
| Compute Sobel X/Y gradients | `compute_gradients()` |
| Accumulate tensor terms and Harris response | `compute_harris_response()` |
| Relative threshold + 3×3 NMS | `detect_keypoints()` |
| Draw crosses, write PPM | `save_marked_ppm()` |

**Compute complexity:** `O(W × H)` for fixed-size neighborhoods.  
**Memory complexity:** `O(W × H)` for image-derived arrays, the response map, and the worst-case keypoint buffer.

This is a learning-oriented C baseline, without OpenCV. Image boundaries, input-PGM header handling, tensor smoothing, threshold selection, and memory footprint are points to revisit in a more robust implementation.

---

## 12. What remains for deeper study?

The key mathematical follow-up is **why** the Harris response uses:

`R = det(M) − k·trace(M)²`

That will also clarify the contrast with **Shi-Tomasi**, which directly scores the smaller eigenvalue:

`score = min(λ1, λ2)`

**Takeaway:** Gradients are measured **per pixel**; the structure tensor aggregates local gradients; its principal variation strengths distinguish flat regions, edges, and corners; the Harris score selects corner candidates; thresholding and NMS produce reusable keypoints; visualization belongs in common code.
