#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <math.h>
#include <limits.h>

typedef struct {
    int x;
    int y;
    float response;
} Keypoint;

/* Read a binary PGM (P5) image.
   Assumes a simple 8-bit PGM with no comments. */
uint8_t* read_pgm(const char* filename, int* width, int* height)
{
    FILE* fp = fopen(filename, "rb");
    if (!fp)
        return NULL;

    char magic[3];
    int maxval;

    if (fscanf(fp, "%2s", magic) != 1 ||
        magic[0] != 'P' || magic[1] != '5' ||
        fscanf(fp, "%d %d %d", width, height, &maxval) != 3 ||
        *width < 1 || *height < 1 ||
        maxval != 255 ||
        (size_t)*width > SIZE_MAX / (size_t)*height) 
    {
        fclose(fp);
        return NULL;
    }

    /* Consume the required whitespace after the PGM header. */
    int separator = fgetc(fp);
    if (separator == EOF || separator != ' ' &&
        separator != '\n' && separator != '\r' &&
        separator != '\t') 
    {
        fclose(fp);
        return NULL;
    }

    size_t size = (size_t)*width * (size_t)*height;
    uint8_t* image = malloc(size);

    if (!image) {
        fclose(fp);
        return NULL;
    }

    if (fread(image, 1, size, fp) != size) {
        free(image);
        fclose(fp);
        return NULL;
    }

    fclose(fp);
    return image;
}

/* Calculate gradients with 3x3 Sobel kernels. */
/* STEP 1: Image gradients.
   gx = how fast brightness changes left -> right
   gy = how fast brightness changes top -> bottom
   Sobel kernels (3x3):
        gx: -1 0 +1      gy: -1 -2 -1
            -2 0 +2           0  0  0
            -1 0 +1          +1 +2 +1                               
*/
void compute_gradients(const uint8_t* image, int width, int height, float* gx, float* gy)
{
    for (int y = 1; y < height - 1; y++) 
    {
        for (int x = 1; x < width - 1; x++) 
        {

            int p00 = image[(y - 1) * width + (x - 1)];
            int p01 = image[(y - 1) * width + x];
            int p02 = image[(y - 1) * width + (x + 1)];

            int p10 = image[y * width + (x - 1)];
            int p12 = image[y * width + (x + 1)];

            int p20 = image[(y + 1) * width + (x - 1)];
            int p21 = image[(y + 1) * width + x];
            int p22 = image[(y + 1) * width + (x + 1)];

            gx[y * width + x] = (float)(-p00 + p02 - 2 * p10 + 2 * p12 - p20 + p22);
            gy[y * width + x] = (float)(-p00 - 2 * p01 - p02 + p20 + 2 * p21 + p22);
        }
    }
}

/* Compute Harris response over a 3x3 neighborhood. */
/* STEP 2: Harris response.
   Around each pixel, add up over a 3x3 window:
        sxx = sum(gx*gx)   syy = sum(gy*gy)   sxy = sum(gx*gy)
   Then:
        det   = sxx*syy - sxy*sxy
        trace = sxx + syy
        R     = det - k * trace * trace        (k = 0.04)
   R large and positive -> corner.  R negative -> edge.  R near 0 -> flat. 
*/
void compute_harris_response(const float* gx, const float* gy, int width, int height, float* response)
{
    const float k = 0.04f;

    for (int y = 2; y < height - 2; y++) 
    {
        for (int x = 2; x < width - 2; x++) 
        {

            float sxx = 0.0f;
            float syy = 0.0f;
            float sxy = 0.0f;

            for (int dy = -1; dy <= 1; dy++) 
            {
                for (int dx = -1; dx <= 1; dx++) 
                {
                    int idx = (y + dy) * width + (x + dx);

                    float ix = gx[idx];
                    float iy = gy[idx];

                    sxx += ix * ix;
                    syy += iy * iy;
                    sxy += ix * iy;
                }
            }

            float det = sxx * syy - sxy * sxy;
            float trace = sxx + syy;

            response[y * width + x] = det - k * trace * trace;
        }
    }
}

/* Threshold + 3x3 non-maximum suppression.
   Returns the number of detected keypoints. */
   /* STEP 3: Pick the corners.
      (a) keep pixels where R is above 1% of the biggest R
      (b) keep a pixel only if it is the largest in its 3x3 neighborhood
          (non-maximum suppression), so each corner gives ONE point. 
*/
int detect_keypoints(const float* response, int width, int height, Keypoint* points)
{
    float max_response = 0.0f;

    for (int i = 0; i < width * height; i++) 
    {
        if (response[i] > max_response)
            max_response = response[i];
    }

    if (max_response <= 0.0f)
        return 0;

    float threshold = 0.01f * max_response;
    int count = 0;

    for (int y = 3; y < height - 3; y++) 
    {
        for (int x = 3; x < width - 3; x++) 
        {

            int idx = y * width + x;
            float current = response[idx];

            if (current <= threshold)
                continue;

            int is_maximum = 1;

            for (int dy = -1; dy <= 1 && is_maximum; dy++) 
            {
                for (int dx = -1; dx <= 1; dx++) {

                    if (dx == 0 && dy == 0)
                        continue;

                    int nidx = (y + dy) * width + (x + dx);

                    /* Resolve equal-response ties deterministically. */
                    if ((response[nidx] > current) ||
                        ((response[nidx] == current) && (nidx < idx)))
                    {
                        is_maximum = 0;
                        break;
                    }
                }
            }

            if (is_maximum) 
            {
                points[count].x = x;
                points[count].y = y;
                points[count].response = current;
                count++;
            }
        }
    }

    return count;
}

/* STEP 4: Draw a red cross on every corner and save a color PPM image. */
int save_marked_ppm(const char* filename, const uint8_t* gray, 
    int width, int height, const Keypoint* points, int count)
{
    size_t pixels = (size_t)width * (size_t)height;

    if (pixels > SIZE_MAX / 3)
        return 0;

    uint8_t* rgb = malloc(pixels * 3);
    if (!rgb)
        return 0;

    /* Convert grayscale to RGB. */
    for (size_t i = 0; i < pixels; i++) 
    {
        rgb[3 * i] = gray[i];
        rgb[3 * i + 1] = gray[i];
        rgb[3 * i + 2] = gray[i];
    }

    /* Draw a small red cross at every keypoint. */
    for (int i = 0; i < count; i++) 
    {

        int x = points[i].x;
        int y = points[i].y;

        for (int d = -3; d <= 3; d++) 
        {

            int xx = x + d;
            int yy = y + d;

            if (xx >= 0 && xx < width) 
            {
                size_t idx = 3 * ((size_t)y * width + xx);
                rgb[idx] = 255;
                rgb[idx + 1] = 0;
                rgb[idx + 2] = 0;
            }

            if (yy >= 0 && yy < height) 
            {
                size_t idx = 3 * ((size_t)yy * width + x);
                rgb[idx] = 255;
                rgb[idx + 1] = 0;
                rgb[idx + 2] = 0;
            }
        }
    }

    FILE* fp = fopen(filename, "wb");
    if (!fp) 
    {
        free(rgb);
        return 0;
    }

    fprintf(fp, "P6\n%d %d\n255\n", width, height);

    int ok = fwrite(rgb, 1, pixels * 3, fp) == pixels * 3;

    if (fclose(fp) != 0)
        ok = 0;

    free(rgb);
    return ok;
}

int main(int argc, char** argv)
{
    //if (argc != 3) {
    //    printf("Usage: %s input.pgm output.ppm\n", argv[0]);
    //    return 1;
    //}

    int width, height;

    uint8_t* image = read_pgm("input.pgm", &width, &height);

    if (!image) {
        printf("Failed to read PGM image\n");
        return 1;
    }

    /* Keep dimensions within the implementation's index range. */
    if (width < 7 || height < 7 ||
        (size_t)width * (size_t)height > INT_MAX / 3) {
        fprintf(stderr, "Unsupported image dimensions\n");
        free(image);
        return 1;
    }

    size_t size = (size_t)width * (size_t)height;

    float* gx = calloc(size, sizeof(float));
    float* gy = calloc(size, sizeof(float));
    float* response = calloc(size, sizeof(float));
    Keypoint* points = malloc(size * sizeof(Keypoint));

    if (!gx || !gy || !response || !points) {
        fprintf(stderr, "Memory allocation failed\n");
        free(image);
        free(gx);
        free(gy);
        free(response);
        free(points);
        return 1;
    }

    compute_gradients(image, width, height, gx, gy);

    compute_harris_response(gx, gy, width, height, response);

    int count = detect_keypoints(response, width, height, points);

    printf("Detected corners: %d\n", count);

    int saved = save_marked_ppm("output.ppm", image, width, height, points, count);

    if (!saved)
        fprintf(stderr, "Failed to save output image\n");

    free(image);
    free(gx);
    free(gy);
    free(response);
    free(points);

    return saved ? 0 : 1;
}
