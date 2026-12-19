# Raw Patch Descriptor

## 1. Feature Detection, Description, and Matching

- **Feature detection:** Identify interesting image locations, such as corners.
- **Feature description:** Represent the local appearance around a detected point using a numerical descriptor.
- **Feature matching:** Compare descriptors to find corresponding locations across images.

A feature's `(x, y)` coordinates alone cannot identify it in another image because its position may change.

## 2. What Is a Raw Patch Descriptor?

A **Raw Patch Descriptor** is a simple representation of the pixel intensities in a fixed-size neighborhood centered on a feature point. For a grayscale image, the pixels are collected in row-major order into a vector.

Example 3 × 3 patch:

| 40 | 42 | 45 |
|---:|---:|---:|
| 41 | 90 | 95 |
| 43 | 92 | 98 |

Descriptor: `[40, 42, 45, 41, 90, 95, 43, 92, 98]`

For an `N × N` patch, the descriptor has **N² values**. Examples: 3 × 3 → 9; 5 × 5 → 25; 7 × 7 → 49.

A raw patch preserves the actual pixel values; it does not inherently normalize illumination, orientation, or scale.

## 3. Extracting the Descriptor: Conceptual Steps

1. Start with a detected or manually selected feature coordinate `(x, y)`.
2. Choose an odd patch size, such as 5 × 5, so the feature is at the center.
3. Read the neighboring pixel intensities.
4. Flatten them in a consistent order to form the descriptor.
5. Handle points too close to image boundaries, where the full patch is unavailable.

The descriptor describes **local appearance**, not the feature's position in the second image.

## 4. Finding the Feature in Another Image

### Approach A: Detect and match

1. Detect features independently in both images.
2. Extract a descriptor at each detected point.
3. Compare the reference descriptor with candidate descriptors in the second image.
4. Select a promising match, subject to quality and consistency checks.

This approach compares detected feature points, rather than every possible pixel location.

### Approach B: Search-window patch matching

1. Extract a reference patch around `(x, y)` in Image 1.
2. Define a search window around an expected position in Image 2.
3. Extract a candidate patch at every valid location in that window.
4. Compare each candidate with the reference patch.
5. Choose the location with the best matching score.

For example, a search radius of 10 pixels gives at most `21 × 21 = 441` candidate centers. If the best match is `(103, 82)` for a reference at `(100, 80)`, the estimated displacement is `(dx, dy) = (3, 2)`.

The search window limits the maximum motion that can be found. Similar-looking patches can produce incorrect matches.

## 5. Matching Metrics: SAD and SSD

Let `A[i]` and `B[i]` be corresponding values in two equally sized descriptors.

### Sum of Absolute Differences (SAD)

`SAD(A, B) = Σ |A[i] - B[i]|`

- Adds absolute pixel differences.
- **Lower SAD means a closer match.**
- Simple and less dominated by large individual differences than SSD.

### Sum of Squared Differences (SSD)

`SSD(A, B) = Σ (A[i] - B[i])²`

- Squares each pixel difference before summing.
- **Lower SSD means a closer match.**
- Penalizes large individual differences more strongly than SAD.

SAD and SSD may choose **different best-match locations** because they weigh pixel differences differently. Both are sensitive to changes in brightness and appearance.

### Brief note on NCC

Normalized cross-correlation is another patch similarity metric. Its zero-mean form (ZNCC) compares intensity patterns after subtracting each patch's mean and normalizing by their variation. It is more tolerant of additive brightness changes and positive contrast scaling than raw SAD/SSD, but needs special handling for near-uniform patches. **Our initial matching exercise focuses on SAD and SSD only.**

## 6. Interpreting Matching Results

For a reference point `(x, y)` and matched point `(match_x, match_y)`:

- `dx = match_x - x`
- `dy = match_y - y`

These values give an estimated **feature displacement** between the two images. They do not by themselves prove that the correspondence is correct.

For a visual comparison, mark the reference feature on Image 1 and show both results on Image 2:

- **Red cross:** SAD match.
- **Blue cross:** SSD match.
- **Green cross:** Both metrics select exactly the same location.

The markers identify **patch centers**, not the entire descriptor regions. The exact coordinates and scores are also useful when markers overlap.

## 7. Limitations of Raw Patch Descriptors

- **Brightness changes:** Absolute intensity differences can increase even for the same scene point.
- **Rotation:** Rotated appearance rearranges pixels within the patch.
- **Scale changes:** The same physical feature may occupy a different-sized region.
- **Small misalignment:** Even a one-pixel shift can change the descriptor substantially, especially near edges.
- **Repetitive or uniform textures:** Different locations can look similar, making matches ambiguous.
- **Occlusion and large motion:** The true feature may be hidden or outside the search window.

Raw patches are therefore a useful **baseline** for understanding local appearance matching, but not a robust general-purpose descriptor for all imaging conditions.

## 8. Key Takeaways

1. A raw patch descriptor is simply the local pixel-intensity neighborhood represented as a vector.
2. The descriptor and the matching metric are separate concepts.
3. SAD and SSD compare raw patches by minimizing intensity differences.
4. Feature matching can compare detected points or search candidate locations in a window.
5. A best numerical score is not necessarily a correct physical correspondence.
6. Comparing SAD and SSD locations visually helps reveal when the metrics agree or disagree.
