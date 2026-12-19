# Laplacian of Gaussian (LoG): Interview and Implementation Notes

## What is LoG?

**LoG is a multi-scale blob detector** used to identify bright or dark image regions and estimate their centers and characteristic sizes.

## Algorithm: interview sequence

1. **Gaussian smoothing:** Blur the grayscale image to reduce noise and examine image structures at a chosen scale.
2. **Laplacian:** Measure the curvature of the smoothed image `L` using second spatial derivatives:

   $$\nabla^2L = \frac{\partial^2L}{\partial x^2} + \frac{\partial^2L}{\partial y^2}$$

3. **Multiple scales:** Repeat the process for different Gaussian standard deviations $\sigma$ to find blobs of different sizes.
4. **Scale normalization:** Multiply the Laplacian by $\sigma^2$ so responses across scales can be compared:

   $$R(x,y,\sigma)=\sigma^2\nabla^2L(x,y,\sigma)$$

5. **Find extrema:** Search for strong local maxima or minima in image position and scale. For an interior scale, compare a candidate against **26 neighbors**: 8 in the same response image, 9 in the preceding scale, and 9 in the next scale. Reject weak responses.
6. **Estimate radius:** For an ideal circular blob, $r\approx\sqrt{2}\sigma$.

### Bright and dark blob response signs

For the standard Laplacian $L_{xx}+L_{yy}$:

- **Bright blob on dark background:** negative response near its center (local minimum).
- **Dark blob on bright background:** positive response near its center (local maximum).
- **Flat region:** response near zero.

The signs reverse if an implementation uses the *negative* Laplacian.

### Why take the Laplacian after Gaussian blur?

Gaussian blur reduces noise and turns abrupt transitions into smoother intensity profiles. It does **not** directly identify blob centers. The Laplacian measures **intensity curvature**: a smoothed bright peak tends to give a negative center response, a dark valley a positive response, and a flat region approximately zero. The result is a response image in which blob-like structures can be searched.

**Important:** A strong Laplacian response alone does not prove that a blob exists; edges and other structures can also respond. We therefore check spatial-and-scale extrema and reject weak candidates. Gaussian sigma controls the scale of structures examined; the extremum's sigma helps estimate blob size.

## 30-second interview answer

> Laplacian of Gaussian is a multi-scale blob detection technique. First, we smooth the image with a Gaussian filter and compute the Laplacian to measure second-order intensity changes. We repeat this at multiple scales and normalize the responses by sigma squared so they can be compared fairly. Local extrema across position and scale identify candidate blob centers, and the scale at an extremum estimates blob size.

## Implementation doubts clarified

### 1. Scale index vs. Gaussian sigma

`scale` is an **array index**, not the actual Gaussian sigma. Sigma can be fractional.

```c
float sigmas[SCALE_COUNT];
for (int scale = 0; scale < SCALE_COUNT; scale++)
{
    sigmas[scale] = 1.5f * powf(1.25f, (float)scale);
}
```

- Start with $\sigma=1.5$ pixels; multiply by **1.25** at each subsequent scale (25% increase).
- Initial values: **1.5, 1.875, 2.34375, 2.9296875, ...**.
- Geometric spacing keeps *relative* scale changes consistent. Integer sigma values are allowed, but integer increments have uneven relative spacing.
- Example: `scale = 2` means `sigma = 2.34375`, not `sigma = 2`.

### 2. Gaussian kernel radius and size

Gaussian blur is still the familiar **matrix convolution**. Instead of hardcoding a 3×3 or 5×5 matrix, we calculate the weights for each sigma.

```c
float sigma = sigmas[scale];
int kernel_radius = (int)ceilf(3.0f * sigma);
int kernel_size = 2 * kernel_radius + 1;
```

- **Kernel radius**: distance in pixels from kernel center to an outermost row or column. A 5×5 kernel has radius 2.
- **Kernel size**: number of rows/columns. `2*radius+1` gives an odd dimension and a well-defined center.
- **Why about `3*sigma`?** A Gaussian extends indefinitely in theory, but distant weights become tiny. Truncating around three standard deviations is a practical convention, not a requirement.
- `ceilf()` rounds upward to an integer number of pixels.

| Sigma | Radius `ceil(3σ)` | Kernel dimensions |
|---:|---:|---:|
| 0.5 | 2 | 5×5 |
| 1.0 | 3 | 7×7 |
| 1.5 | 5 | 11×11 |
| 2.0 | 6 | 13×13 |
| 3.0 | 9 | 19×19 |

A larger sigma spreads the weights more broadly, so a larger kernel captures their contributions.

### 3. Generating the Gaussian matrix

At each kernel offset $(x,y)$ from its center, calculate an unnormalized weight:

$$w(x,y)=e^{-(x^2+y^2)/(2\sigma^2)}$$

At $\sigma=1.5$:

- Center `(0,0)`: weight = **1**.
- One pixel right `(1,0)`: weight ≈ **0.801**.
- One pixel diagonally `(1,1)`: weight ≈ **0.641**.

After calculating all weights, divide each by their sum so the kernel sums to **1**. The Gaussian prefactor $1/(2\pi\sigma^2)$ is not needed when weights are normalized this way. Apply the resulting matrix using ordinary convolution.

**Code-design choice:** Generate the kernel once per sigma, then convolve it with every image pixel. This separates kernel construction from image filtering and avoids repeated exponential calculations.

### 4. Where does the discrete Laplacian formula come from?

Start with the difference of adjacent first differences, assuming one-pixel spacing.

- Horizontal changes: `center - left` and `right - center`.
- Their difference: `(right - center) - (center - left)` = **`right - 2*center + left`**.
- Vertical second difference: **`bottom - 2*center + top`**.
- Add horizontal and vertical terms:

$$\nabla^2L\approx Left+Right+Top+Bottom-4\,Center$$

This is equivalent to the **five-point discrete Laplacian** kernel:

```text
 0   1   0
 1  -4   1
 0   1   0
```

```c
float laplacian = left + right + top + bottom
                  - 4.0f * blurred[center];
```

**Example:** If center = 100 and all four direct neighbors = 80, the response is `4*80 - 4*100 = -80`. If all five values are 100, it is `0`. This captures local curvature, not simply intensity. For pixel spacing $h$ instead of 1, the second-difference expression is divided by $h^2$.

### 5. Kernel radius vs. blob radius

These are **different concepts**:

- **Gaussian kernel radius** ≈ $3\sigma$: the neighborhood used to *blur* the image.
- **Estimated blob radius** ≈ $\sqrt{2}\sigma$: the approximate size of a *detected circular blob*.

### 6. Why do we keep a response image for each scale?

Each sigma produces a blurred image and a scale-normalized Laplacian response image. At a candidate location, we compare its response with nearby pixels **and** corresponding neighborhoods at adjacent scales. This finds local extrema in 3D scale-space, rather than simply choosing the largest response at one pixel.

## C implementation flow

1. Read an 8-bit P5 grayscale PGM image.
2. Generate geometrically spaced sigma values.
3. For each sigma, calculate and normalize a 2D Gaussian kernel.
4. Convolve the image with the kernel.
5. Compute the discrete Laplacian and multiply by $\sigma^2$.
6. Store the response image for that scale.
7. Detect 26-neighbor local extrema and apply a response threshold.
8. Output each candidate's `(x, y, sigma, radius, response)`.
9. Draw **red** circles and center crosses in a color PPM image.

**Practical limits:** Scale sampling, response thresholds, image borders, discrete filtering, and non-circular blobs affect accuracy. This is a readable teaching baseline, not a fully tuned detector.
