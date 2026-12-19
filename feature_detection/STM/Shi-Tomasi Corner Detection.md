# Shi-Tomasi Corner Detection (STM / Good Features to Track)

## 1. Goal and relationship to Harris Corner Detection

**Shi-Tomasi** detects image locations with substantial intensity variation in **both principal directions**. It is often called **Good Features to Track (GFTT)** because such points are useful candidates for subsequent motion tracking.

Like **Harris Corner Detection (HCD)**, it uses image gradients and the same **2 × 2 structure tensor**. The main difference is the **response function**, not the basic gradient calculation.

| Image region | Eigenvalue pattern | Interpretation |
|---|---|---|
| Flat region | Both small | Little intensity change in any direction |
| Straight edge | One large, one small | Motion along the edge is hard to distinguish |
| Corner | Both large | Strong variation in two independent directions |

> A corner is only as strong as its weakest principal direction.

## 2. The structure tensor

For each candidate pixel, calculate horizontal and vertical image gradients, typically with **Sobel operators**:

- $I_x$: horizontal intensity gradient
- $I_y$: vertical intensity gradient

Sum gradient products over a local neighborhood (our initial implementation used **3 × 3**):

$$
M = \begin{bmatrix}
A & B \\
B & C
\end{bmatrix}
$$

$$
A = \sum I_x^2, \qquad B = \sum I_x I_y, \qquad C = \sum I_y^2
$$

- **A:** horizontal gradient energy.
- **C:** vertical gradient energy.
- **B:** cross-term coupling horizontal and vertical gradients.

These sums are computed over the **window**, not only the center pixel. The tensor is symmetric and positive semidefinite; its eigenvalues are nonnegative in exact arithmetic.

### Why the off-diagonal entry B matters

Both Harris and Shi-Tomasi use **all** of $A$, $B$, and $C$. The earlier diagonal examples were deliberately simplified, **not** an indication that Shi-Tomasi ignores $B$.

For a diagonal tensor, e.g.

$$
M = \begin{bmatrix}
100 & 0 \\
0 & 2
\end{bmatrix}
$$

the eigenvalues are directly **100** and **2**, and the principal directions align with the image X/Y axes.

For a non-diagonal tensor:

$$
M = \begin{bmatrix}
100 & 40 \\
40 & 100
\end{bmatrix}
$$

the eigenvalues are **140** and **60**, not 100 and 100. The strongest and weakest principal directions lie at **+45° and −45°** relative to the X axis. The cross-term $B$ changes the principal directions and the eigenvalues.

## 3. Eigenvalues and eigenvectors: interview intuition

Think of a matrix as a transformation of vectors. Certain **special directions** remain on the same line when transformed: these are **eigenvectors**. Their corresponding **eigenvalues** tell how much they are scaled:

$$
Mv = \lambda v, \qquad v \ne 0
$$

A negative eigenvalue reverses the vector's direction; for the structure tensor, eigenvalues are nonnegative.

In **corner detection**:

- **Eigenvector:** principal direction of intensity variation.
- **Eigenvalue:** strength of the local squared-gradient variation along that direction.

For example, if $M = \operatorname{diag}(4,2)$, the horizontal and vertical basis vectors are eigenvectors with eigenvalues **4** and **2**.

**Interview-ready explanation:**

> An eigenvector is a nonzero vector that a matrix maps onto the same line. Its eigenvalue is the scale factor. For the structure tensor used in corner detection, the eigenvectors indicate principal directions of intensity variation, and the eigenvalues quantify variation along them.

## 4. Where the intensity-change error equation fits

Consider shifting a small image window **within the same image** by $(u,v)$ pixels. The sum of squared intensity differences can be written as:

$$
E(u,v) = \sum_{x,y} [I(x+u,y+v) - I(x,y)]^2
$$

For small displacements, first-order Taylor approximation gives:

$$
I(x+u,y+v) - I(x,y) \approx I_x u + I_y v
$$

Substituting and expanding:

$$
\begin{aligned}
E(u,v) &\approx \sum (I_x u + I_y v)^2 \\
&= Au^2 + 2Buv + Cv^2 \\
&= \begin{bmatrix}u & v\end{bmatrix}
\, M \,
\begin{bmatrix}u \\ v\end{bmatrix}
\end{aligned}
$$

This equation **explains why the structure tensor contains useful information about corners**. For unit-length shifts, the maximum and minimum values of this quadratic approximation are the two eigenvalues, attained along their eigenvectors.

For the tensor

$$
M = \begin{bmatrix}
100 & 40 \\
40 & 100
\end{bmatrix}
$$

- Unit horizontal shift: approximate error **100**.
- Unit shift along +45°: approximate error **140**.
- Unit shift along −45°: approximate error **60**.

**Key clarification from our discussion:** Neither the Harris nor the Shi-Tomasi implementation needs to explicitly compute $E(u,v)$ or search over $u,v$. The error equation is a **derivation and interpretation** of the tensor. The actual detector computes gradients, builds $M$, and evaluates its response directly. Detection uses **one image**, not two frames.

## 5. Harris versus Shi-Tomasi response

For the same tensor:

**Harris:**

$$
\begin{aligned}
R_H &= \det(M) - k\,[\operatorname{trace}(M)]^2 \\
&= (AC-B^2) - k(A+C)^2
\end{aligned}
$$

where $k$ is commonly around **0.04–0.06**.

**Shi-Tomasi:**

$$
R_{ST} = \min(\lambda_1,\lambda_2) = \lambda_{\min}
$$

The eigenvalues of the symmetric $2\times 2$ tensor are:

$$
\lambda_{1,2} = \frac{A+C \pm \sqrt{(A-C)^2+4B^2}}{2}
$$

so:

$$
\boxed{R_{ST} = \frac{A+C-\sqrt{(A-C)^2+4B^2}}{2}}
$$

Examples:

| Eigenvalues | Shi-Tomasi response | Interpretation |
|---|---:|---|
| (100, 90) | 90 | Strong corner candidate |
| (150, 5) | 5 | Edge-like; one weak direction |
| (70, 65) | 65 | Good corner candidate |

Shi-Tomasi directly demands that even the **weaker** principal direction have enough variation. Harris combines both eigenvalues through determinant and trace.

## 6. Detection pipeline used in our standalone C experiment

**Input:** 8-bit grayscale **PGM (P5)** image.

1. Compute **Sobel** $I_x$ and $I_y$ gradients.
2. For each eligible pixel, accumulate $A$, $B$, and $C$ from a **3 × 3** neighborhood.
3. Compute the **minimum eigenvalue** and store it in a response matrix (one score per valid pixel).
4. Find the maximum response $R_{\max}$, then apply a relative **quality threshold**:

   $$
   T = q\,R_{\max}
   $$

5. Apply **3 × 3 non-maximum suppression (NMS)** to retain local response maxima; deterministic tie-breaking resolves equal neighboring scores.
6. Sort candidate points by response, **strongest first**.
7. Apply **minimum-distance filtering** to prevent accepted points from clustering too close together.
8. Convert the grayscale image to RGB and draw **red crosses** at selected points.
9. Save **24-bit binary PPM (P6)** output so landmarks remain visible against bright image content.

### Border handling

- A **3 × 3 Sobel** operation needs one pixel around the center.
- A **3 × 3 tensor** then needs another pixel of valid gradients.
- **3 × 3 NMS** needs another pixel around the response.

The example implementation consequently skipped **2 pixels** on each edge while calculating responses and **3 pixels** while selecting NMS maxima.

## 7. Triangle test: too many apparent corners on edges

**Observation:** With the initial settings, a triangle produced **more than twice as many detections as Harris**, including many along its edges. White one-pixel marks were also hard to locate.

### Why can this happen?

- An ideal straight edge has one very small eigenvalue, but **rasterization/staircase effects**, local changes in gradient orientation, noise, and finite windows can create a nonzero smaller eigenvalue.
- With **quality level 0.01**, even responses at **1% of the image's maximum** could pass thresholding.
- A **3 × 3 NMS neighborhood** only removes immediate non-maxima; more distant edge responses may survive.
- A corner detector estimates *local intensity structure*, not geometric polygon vertices as such.

### Changes tested successfully

| Setting | Initial | Working update |
|---|---|---|
| `QUALITY_LEVEL` | **0.01** | **0.05** (5% of maximum response) |
| NMS | **3 × 3** | **3 × 3**, unchanged |
| Tensor window | **3 × 3** | **3 × 3**, unchanged |
| Minimum distance | None | **8 pixels** |
| Rendering | White pixel on PGM | **Red + cross**, radius **3 pixels** |
| Output | `output.pgm` | `output.ppm` (RGB, P6) |

Candidates are sorted strongest-first, then candidates within **8 pixels** of already accepted stronger points are rejected. **The user confirmed this updated version worked perfectly on the test image.**

**Important nuance:** Minimum-distance filtering improves spatial distribution, but by itself cannot prove that a point is a true corner. Likewise, increasing the quality threshold may discard weak real corners. If edge artifacts return on other images, experiment with a **5 × 5 structure-tensor window** and adjust border handling accordingly; this was discussed but **not needed for the successful triangle test**.

### Numerical note

The direct expression for $\lambda_{\min}$ subtracts two potentially similar numbers and can lose precision near an edge. An alternative is to compute $\lambda_{\max}$ and use

$$
\lambda_{\min} = \frac{\det(M)}{\lambda_{\max}}
$$

when $\lambda_{\max}>0$. This was discussed as an optional numerical improvement, **not** a confirmed fix required for this test.

## 8. Connection to feature tracking and Lucas-Kanade

Shi-Tomasi detects useful **feature locations in a single frame**. **Lucas-Kanade** estimates displacement of image content **between frames**. Tracking a point is easier when intensity changes in two independent directions; a lone straight edge suffers from the **aperture problem** because motion along the edge is poorly constrained.

Lucas-Kanade uses a related gradient matrix when solving for motion. If one eigenvalue is close to zero, the motion estimate may become unreliable. This motivates choosing points with a large **minimum eigenvalue**.

However, even a strong corner is not guaranteed to track successfully: large displacement, occlusion, and appearance changes can cause failure.

**Planned learning sequence:** Finish Shi-Tomasi theory and standalone C implementation first (done); cover **Lucas-Kanade basics** next, without committing to a C implementation; then explore **FAST**, another detector. FAST and Lucas-Kanade are *not* the same kind of algorithm, and implementing Lucas-Kanade is **not** required to implement FAST.

## 9. Quick revision

- **Same tensor:** Harris and Shi-Tomasi use the same tensor:

  $$
  M = \begin{bmatrix}A & B \\ B & C\end{bmatrix}
  $$

- **Different response:** Harris uses $\det(M)-k\operatorname{trace}(M)^2$; Shi-Tomasi uses $\lambda_{\min}$.
- **Both A, B, C matter:** $B$ accounts for coupling and rotated principal directions.
- **Eigenvector:** principal direction; **eigenvalue:** variation strength along it.
- **Intensity-change error:** theoretical explanation of $M$, **not** an extra runtime step.
- **One-frame detection:** Shi-Tomasi itself does not compute optical flow.
- **Post-processing matters:** threshold, NMS, response ranking, minimum spacing, and clear visualization influence usable detections.
- **Our tested output:** `input.pgm` → red-cross-marked `output.ppm`; no C source included in these notes.
