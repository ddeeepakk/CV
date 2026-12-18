#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>

#define FAST_N 9

typedef struct {
    int x;
    int y;
    int score;
} Keypoint;

/*
 * FAST-9 circle offsets.
 * Center pixel is (x, y).
 * Coordinates are (dx, dy), starting at top and moving clockwise.
 */
static const int circle[16][2] = 
                {
                    {  0, -3 },{  1, -3 },{  2, -2 },{  3, -1 },
                    {  3,  0 },{  3,  1 },{  2,  2 },{  1,  3 },
                    {  0,  3 },{ -1,  3 },{ -2,  2 },{ -3,  1 },
                    { -3,  0 },{ -3, -1 },{ -2, -2 },{ -1, -3 }
                };

/*
 * Calculate FAST-9 corner strength.
 *
 * For every possible 9-pixel circular arc:
 *   1. Find the minimum brighter contrast.
 *   2. Find the minimum darker contrast.
 *
 * Return the strongest qualifying arc contrast.
 *
 * A returned score > threshold means FAST-9 corner detected.
 */
int fast9_score(const uint8_t* image, int width, int stride, int x, int y)
{
    int center = image[y * stride + x];
    int best_score = 0;

    //(void)width;  // Boundary checking is done by the caller.

    // Try all 16 possible starting positions.
    for (int start = 0; start < 16; start++) 
    {
        int min_bright = 255;
        int min_dark = 255;

        // Examine 9 consecutive positions on the circle.
        for (int i = 0; i < FAST_N; i++) 
        {

            int index = (start + i) % 16;

            int dx = circle[index][0];
            int dy = circle[index][1];

            int neighbor = image[(y + dy) * stride + (x + dx)];

            int bright_difference = neighbor - center;
            int dark_difference = center - neighbor;

            if (bright_difference < min_bright)
                min_bright = bright_difference;

            if (dark_difference < min_dark)
                min_dark = dark_difference;
        }

        if (min_bright > best_score)
            best_score = min_bright;

        if (min_dark > best_score)
            best_score = min_dark;
    }

    return best_score;
}

/*
 * FAST-9 detector with 3x3 NMS.
 *
 * Returns the number of stored keypoints.
 * max_keypoints is the capacity of the output array.
 */
int fast9_detect(const uint8_t* image, int width, int height, int stride,
                            int threshold, Keypoint* keypoints, int max_keypoints)
{
    int count = 0;

    if (!image || !keypoints || width < 7 || height < 7 ||
        stride < width || threshold < 0 || threshold > 255 || max_keypoints <= 0)
        return 0;

    // Allocate score map, initialized to zero.
    int* scores = calloc((size_t)width * height, sizeof(int));

    if (!scores)
        return 0;

    /*
     * Step 1: Calculate FAST scores.
     * Skip the 3-pixel border.
     */
    for (int y = 3; y < height - 3; y++) 
    {
        for (int x = 3; x < width - 3; x++) 
        {

            int score = fast9_score(image, width, stride, x, y);

            if (score > threshold)
                scores[y * width + x] = score;
        }
    }

    /*
     * Step 2: Non-Maximum Suppression.
     *
     * Keep a corner only if its score is strictly greater
     * than all 8 neighboring scores.
     */
    for (int y = 3; y < height - 3; y++) 
    {
        for (int x = 3; x < width - 3; x++) 
        {
            int score = scores[y * width + x];

            if (score == 0)
                continue;

            bool is_maximum = true;

            for (int dy = -1; dy <= 1 && is_maximum; dy++) 
            {
                for (int dx = -1; dx <= 1; dx++) 
                {
                    if (dx == 0 && dy == 0)
                        continue;

                    int neighbor_score = scores[(y + dy) * width + (x + dx)];

                    if (neighbor_score > score) 
                    {
                        is_maximum = false;
                        break;
                    }
                }
            }

            if (!is_maximum)
                continue;

            // Store detected keypoint.
            keypoints[count].x = x;
            keypoints[count].y = y;
            keypoints[count].score = score;

            count++;

            if (count >= max_keypoints) 
            {
                free(scores);
                return count;
            }
        }
    }

    free(scores);
    return count;
}

/*
 * Read an 8-bit binary PGM (P5) image.
 * Returns allocated pixel buffer.
 * Caller must free it.
 */
uint8_t* read_pgm(const char* filename, int* width, int* height)
{
    FILE* fp = fopen(filename, "rb");

    if (!fp) 
    {
        perror("Input file");
        return NULL;
    }

    char magic[3];
    int maxval;

    if (fscanf(fp, "%2s", magic) != 1 ||
        strcmp(magic, "P5") != 0 ||
        fscanf(fp, "%d %d", width, height) != 2 ||
        fscanf(fp, "%d", &maxval) != 1) 
    {
        fclose(fp);
        return NULL;
    }

    if (*width <= 0 || *height <= 0 || maxval != 255) 
    {
        fclose(fp);
        return NULL;
    }

    // Consume the whitespace separating header and pixel data.
    if (fgetc(fp) == EOF) 
    {
        fclose(fp);
        return NULL;
    }

    size_t size = (size_t)(*width) * (*height);

    if (size / (size_t)(*width) != (size_t)(*height)) 
    {
        fclose(fp);
        return NULL;
    }

    uint8_t* image = malloc(size);

    if (!image) 
    {
        fclose(fp);
        return NULL;
    }

    if (fread(image, 1, size, fp) != size) 
    {
        free(image);
        fclose(fp);
        return NULL;
    }

    fclose(fp);
    return image;
}

int write_ppm(const char* filename, const uint8_t* image, int width, int height)
{
    FILE* fp = fopen(filename, "wb");

    if (!fp)
        return -1;

    fprintf(fp, "P6\n%d %d\n255\n", width, height);

    size_t size = (size_t)width * height * 3;

    int result = (fwrite(image, 1, size, fp) == size) ? 0 : -1;

    if (fclose(fp) != 0)
        result = -1;

    return result;
}

void draw_red_cross(uint8_t* rgb, int width, int height, int x, int y)
{
    const int radius = 5;

    // Horizontal line
    for (int dx = -radius; dx <= radius; dx++) 
    {
        int px = x + dx;

        if (px < 0 || px >= width)
            continue;

        int index = (y * width + px) * 3;

        rgb[index + 0] = 255;  // R
        rgb[index + 1] = 0;    // G
        rgb[index + 2] = 0;    // B
    }

    // Vertical line
    for (int dy = -radius; dy <= radius; dy++) 
    {
        int py = y + dy;

        if (py < 0 || py >= height)
            continue;

        int index = (py * width + x) * 3;

        rgb[index + 0] = 255;
        rgb[index + 1] = 0;
        rgb[index + 2] = 0;
    }
}

int main(int argc, char* argv[])
{
    //if (argc != 3) 
    //{
    //    printf("Usage: %s input.pgm output.ppm\n", argv[0]);
    //    return 1;
    //}

    int width, height;

    uint8_t* image = read_pgm("input.pgm", &width, &height);

    if (!image) 
    {
        printf("Failed to read input image\n");
        return 1;
    }

    size_t total_pixels = (size_t)width * height;

    // Allocate output RGB image.
    uint8_t* rgb = malloc(total_pixels * 3);

    // Allocate keypoint array.
    Keypoint* keypoints = malloc(total_pixels * sizeof(Keypoint));

    if (!rgb || !keypoints) 
    {
        printf("Memory allocation failed\n");
        free(image);
        free(rgb);
        free(keypoints);
        return 1;
    }

    // Convert grayscale input to RGB output.
    for (size_t i = 0; i < total_pixels; i++) 
    {
        rgb[3 * i + 0] = image[i];
        rgb[3 * i + 1] = image[i];
        rgb[3 * i + 2] = image[i];
    }

    // FAST-9 detection.
    int threshold = 20;

    int count = fast9_detect(image, width, height, width, 
                    threshold, keypoints, (int)total_pixels);

    printf("Detected %d FAST-9 corners\n", count);

    // Draw red crosses at detected corners.
    for (int i = 0; i < count; i++) 
    {
        draw_red_cross(rgb, width, height, keypoints[i].x, keypoints[i].y);
    }

    // Save RGB output.
    if (write_ppm("output.ppm", rgb, width, height) != 0)
    {
        printf("Failed to write output image\n");
    }

    free(image);
    free(rgb);
    free(keypoints);

    return 0;
}
