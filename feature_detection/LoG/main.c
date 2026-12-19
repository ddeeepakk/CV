/*
 * Multi-scale Laplacian of Gaussian (LoG) blob detection.
 *
 * Input : input.pgm  (8-bit binary PGM, P5)
 * Output: output.ppm (color PPM, P6, with red blob markers)
 *
 * Compile: gcc -std=c99 -Wall -Wextra log_blob_detector_readable.c -lm -o log_blob_detector
 * Run    : ./log_blob_detector
 *
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>

#define PI 3.14159265358979323846
#define SCALE_COUNT 12
#define MAX_BLOBS 1000
#define RESPONSE_THRESHOLD 30.0f

typedef struct
{
    int x, y;           // Blob center in image coordinates
    float sigma;        // Gaussian scale where the blob was detected
    float radius;       // Estimated blob radius in pixels
    float response;     // Scale-normalized LoG response
} Blob;

/* Read the next PGM header token, ignoring spaces and # comments. */
static int next_token(FILE* file, char* token, int capacity)
{
    int character;
    int length = 0;

    // Skip whitespace and comment lines before the next token.
    while (1)
    {
        character = fgetc(file);
        if (character == EOF)
            return 0;

        if (character == '#')
        {
            while (character != '\n' && character != EOF)
                character = fgetc(file);
            continue;
        }

        if (character == ' ' || character == '\n' || character == '\r' || character == '\t')
            continue;

        break;
    }

    // Read the token itself.
    while (character != EOF && character != ' ' && character != '\n' &&
        character != '\r' && character != '\t')
    {
        if (length >= capacity - 1)
            return 0;

        token[length++] = (char)character;
        character = fgetc(file);
    }

    token[length] = '\0';
    return 1;
}

/* Read a binary 8-bit grayscale PGM image into a one-dimensional array. */
static uint8_t* read_pgm(const char* filename, int* width, int* height)
{
    FILE* file = fopen(filename, "rb");
    char token[64];
    uint8_t* image = NULL;

    if (!file)
        return NULL;

    // P5 means binary grayscale PGM.
    if (!next_token(file, token, sizeof(token)) || strcmp(token, "P5") != 0)
        goto read_error;

    if (!next_token(file, token, sizeof(token)))
        goto read_error;
    *width = atoi(token);

    if (!next_token(file, token, sizeof(token)))
        goto read_error;
    *height = atoi(token);

    if (!next_token(file, token, sizeof(token)) || atoi(token) != 255)
        goto read_error;

    if (*width < 5 || *height < 5 || *width > 10000 || *height > 10000)
        goto read_error;

    size_t pixel_count = (size_t)(*width) * (size_t)(*height);
    image = malloc(pixel_count);
    if (!image)
        goto read_error;

    if (fread(image, 1, pixel_count, file) != pixel_count)
        goto read_error;

    fclose(file);
    return image;

read_error:
    free(image);
    fclose(file);
    return NULL;
}

/*
 * Build a 2D Gaussian kernel for one sigma value.
 * Kernel radius = ceil(3*sigma), so most Gaussian weight is included.
 * Normalization makes the sum of all kernel weights equal to 1.
 */
static void create_gaussian_kernel(float* kernel, int radius, float sigma)
{
    int kernel_size = 2 * radius + 1;
    float weight_sum = 0.0f;

    for (int ky = -radius; ky <= radius; ky++)
    {
        for (int kx = -radius; kx <= radius; kx++)
        {
            float distance_squared = (float)(kx * kx + ky * ky);
            float weight = expf(-distance_squared / (2.0f * sigma * sigma));
            int kernel_index = (ky + radius) * kernel_size + (kx + radius);

            kernel[kernel_index] = weight;
            weight_sum += weight;
        }
    }

    // Divide every weight by the sum so a constant image stays constant.
    for (int i = 0; i < kernel_size * kernel_size; i++)
    {
        kernel[i] /= weight_sum;
    }
}

/*
 * Convolve the grayscale image with the precomputed Gaussian kernel.
 * At image boundaries, use the nearest valid pixel (clamping).
 */
static void apply_gaussian_blur(const uint8_t* source, float* blurred,
    int width, int height, const float* kernel, int radius)
{
    int kernel_size = 2 * radius + 1;

    for (int y = 0; y < height; y++)
    {
        for (int x = 0; x < width; x++)
        {
            float weighted_sum = 0.0f;

            // Visit every kernel position around image pixel (x, y).
            for (int ky = -radius; ky <= radius; ky++)
            {
                for (int kx = -radius; kx <= radius; kx++)
                {
                    int image_x = x + kx;
                    int image_y = y + ky;

                    // Clamp coordinates so we never read outside the image.
                    if (image_x < 0)
                        image_x = 0;
                    if (image_x >= width)
                        image_x = width - 1;
                    if (image_y < 0)
                        image_y = 0;
                    if (image_y >= height)
                        image_y = height - 1;

                    int image_index = image_y * width + image_x;
                    int kernel_index = (ky + radius) * kernel_size + (kx + radius);

                    weighted_sum += source[image_index] * kernel[kernel_index];
                }
            }

            blurred[y * width + x] = weighted_sum;
        }
    }
}

/*
 * Discrete Laplacian: left + right + top + bottom - 4*center.
 * Multiply by sigma^2 to compare responses across Gaussian scales.
 */
static void normalized_laplacian(const float* blurred, float* response,
                                        int width, int height, float sigma)
{
    memset(response, 0, (size_t)width * height * sizeof(float));

    // A 4-neighbor Laplacian needs one valid pixel on each side.
    for (int y = 1; y < height - 1; y++)
    {
        for (int x = 1; x < width - 1; x++)
        {
            int center = y * width + x;
            float left = blurred[center - 1];
            float right = blurred[center + 1];
            float top = blurred[center - width];
            float bottom = blurred[center + width];

            // discreet formulation of laplacian
            float laplacian = left + right + top + bottom - 4.0f * blurred[center];
            response[center] = sigma * sigma * laplacian;
        }
    }
}

/*
 * A candidate is a strict local maximum or minimum in 3D scale-space.
 * Compare it with 8 neighbors at the same scale and 9 at each adjacent
 * scale: 26 neighbors in total. Ignore weak responses and image borders.
 */
static int detect_blobs(float** responses, const float* sigmas,
                    int width, int height, Blob* blobs, int capacity)
{
    int blob_count = 0;

    // First and last scales have no neighbors on both sides.
    for (int scale = 1; scale < SCALE_COUNT - 1; scale++)
    {
        // Avoid detections near borders affected by Gaussian filtering.
        int margin = (int)ceilf(3.0f * sigmas[scale + 1]) + 2;

        for (int y = margin; y < height - margin; y++)
        {
            for (int x = margin; x < width - margin; x++)
            {
                float candidate = responses[scale][y * width + x];

                if (fabsf(candidate) < RESPONSE_THRESHOLD)
                    continue;

                int is_maximum = 1;
                int is_minimum = 1;

                for (int scale_offset = -1; scale_offset <= 1; scale_offset++)
                {
                    for (int dy = -1; dy <= 1; dy++)
                    {
                        for (int dx = -1; dx <= 1; dx++)
                        {
                            // Do not compare the candidate against itself.
                            if (scale_offset == 0 && dx == 0 && dy == 0)
                                continue;

                            int neighbor_scale = scale + scale_offset;
                            int neighbor_index = (y + dy) * width + (x + dx);
                            float neighbor = responses[neighbor_scale][neighbor_index];

                            //for extremum; this will never be true in the neighbourhood
                            if (candidate <= neighbor)
                                is_maximum = 0;
                            if (candidate >= neighbor)
                                is_minimum = 0;
                        }
                    }
                }

                if (is_maximum || is_minimum)
                {
                    if (blob_count >= capacity)
                        return blob_count;

                    Blob* blob = &blobs[blob_count];
                    blob->x = x;
                    blob->y = y;
                    blob->sigma = sigmas[scale];
                    blob->radius = sqrtf(2.0f) * blob->sigma;
                    blob->response = candidate;
                    blob_count++;
                }
            }
        }
    }

    return blob_count;
}

/* Set one RGB pixel to pure red, after checking image boundaries. */
static void draw_red_pixel(uint8_t* rgb, int width, int height, int x, int y)
{
    if (x < 0 || x >= width || y < 0 || y >= height)
        return;

    int index = 3 * (y * width + x);
    rgb[index] = 255;
    rgb[index + 1] = 0;
    rgb[index + 2] = 0;
}

/* Save a color image with a red circle (estimated radius) and center cross. */
static int save_marked_ppm(const char* filename, const uint8_t* grayscale,
    int width, int height, const Blob* blobs, int blob_count)
{
    size_t pixel_count = (size_t)width * height;
    uint8_t* rgb = malloc(3 * pixel_count);
    if (!rgb)
        return 0;

    // Copy grayscale intensity into R, G, and B channels.
    for (size_t i = 0; i < pixel_count; i++)
    {
        rgb[3 * i] = grayscale[i];
        rgb[3 * i + 1] = grayscale[i];
        rgb[3 * i + 2] = grayscale[i];
    }

    for (int i = 0; i < blob_count; i++)
    {
        int center_x = blobs[i].x;
        int center_y = blobs[i].y;
        int radius = (int)lroundf(blobs[i].radius);

        // Draw circle perimeter using x = cx + r*cos(theta), y = cy + r*sin(theta).
        for (int angle_degrees = 0; angle_degrees < 360; angle_degrees++)
        {
            float angle_radians = (float)(angle_degrees * PI / 180.0);
            int circle_x = center_x + (int)lroundf(radius * cosf(angle_radians));
            int circle_y = center_y + (int)lroundf(radius * sinf(angle_radians));

            draw_red_pixel(rgb, width, height, circle_x, circle_y);
        }

        // Draw a small red + at the detected blob center.
        for (int offset = -2; offset <= 2; offset++)
        {
            draw_red_pixel(rgb, width, height, center_x + offset, center_y);
            draw_red_pixel(rgb, width, height, center_x, center_y + offset);
        }
    }

    FILE* file = fopen(filename, "wb");
    if (!file)
    {
        free(rgb);
        return 0;
    }

    fprintf(file, "P6\n%d %d\n255\n", width, height);
    int success = (fwrite(rgb, 3, pixel_count, file) == pixel_count);

    fclose(file);
    free(rgb);
    return success;
}

int main(void)
{
    int width = 0;
    int height = 0;
    const char* input_filename = "input.pgm";
    const char* output_filename = "output.ppm";

    uint8_t* image = read_pgm(input_filename, &width, &height);
    if (!image)
    {
        fprintf(stderr, "Could not read 8-bit P5 image: %s\n", input_filename);
        return 1;
    }

    /* Each index selects a Gaussian sigma, not an integer sigma value.
     * Start at 1.5; multiply by 1.25 for a consistent 25%% scale increase.
     */
    float sigmas[SCALE_COUNT];
    for (int scale = 0; scale < SCALE_COUNT; scale++)
    {
        sigmas[scale] = 1.5f * powf(1.25f, (float)scale);
    }

    size_t pixel_count = (size_t)width * height;
    float* blurred = malloc(pixel_count * sizeof(float));
    float* responses[SCALE_COUNT] = { 0 };

    if (!blurred)
    {
        free(image);
        return 1;
    }

    // Build one scale-normalized LoG response image for each sigma.
    for (int scale = 0; scale < SCALE_COUNT; scale++)
    {
        // Select the Gaussian sigma for the current scale.
        float sigma = sigmas[scale];

        // Extend the kernel approximately 3 sigma from its center; to capture most of the Gaussian distribution.
        int kernel_radius = (int)ceilf(3.0f * sigma);

        // Calculate the odd-sized kernel width/height (e.g., radius 2 = 5x5).
        int kernel_size = 2 * kernel_radius + 1;

        float* kernel = malloc((size_t)kernel_size * kernel_size * sizeof(float));
        responses[scale] = malloc(pixel_count * sizeof(float));

        if (!kernel || !responses[scale])
        {
            free(kernel);
            fprintf(stderr, "Out of memory at scale %d\n", scale);
            goto cleanup_error;
        }

        create_gaussian_kernel(kernel, kernel_radius, sigma);
        apply_gaussian_blur(image, blurred, width, height, kernel, kernel_radius);
        normalized_laplacian(blurred, responses[scale], width, height, sigma);

        printf("Scale %2d: sigma = %.2f\n", scale, sigma);
        free(kernel);  // This kernel is no longer needed after this scale.
    }

    Blob blobs[MAX_BLOBS];
    int blob_count = detect_blobs(responses, sigmas, width, height, blobs, MAX_BLOBS);

    printf("Detected %d candidate blobs\n", blob_count);
    for (int i = 0; i < blob_count; i++)
    {
        printf("  Center=(%d, %d), radius=%.1f, response=%.1f\n",
            blobs[i].x, blobs[i].y, blobs[i].radius, blobs[i].response);
    }

    if (!save_marked_ppm(output_filename, image, width, height, blobs, blob_count))
    {
        fprintf(stderr, "Failed to write %s\n", output_filename);
        goto cleanup_error;
    }

    printf("Saved marked image: %s\n", output_filename);

    for (int scale = 0; scale < SCALE_COUNT; scale++)
    {
        free(responses[scale]);
    }
    free(blurred);
    free(image);
    return 0;

cleanup_error:
    for (int scale = 0; scale < SCALE_COUNT; scale++)
    {
        free(responses[scale]);
    }
    free(blurred);
    free(image);
    return 1;
}
