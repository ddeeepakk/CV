#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <ctype.h>

#define QUALITY_LEVEL 0.05f
#define MIN_DISTANCE 8
#define CROSS_RADIUS 3

typedef struct
{
    int width;
    int height;
    uint8_t* data;
} Image;

typedef struct
{
    int x;
    int y;
    float response;
} Corner;


/* Read PGM header token, skipping whitespace and comments. */
static int read_token(FILE* fp, char* token, size_t capacity)
{
    int ch;
    size_t len = 0;

    do
    {
        ch = fgetc(fp);

        if (ch == '#')
        {
            while (ch != '\n' && ch != EOF)
                ch = fgetc(fp);
        }

    } while (ch != EOF && isspace((unsigned char)ch));

    if (ch == EOF)
        return 0;

    while (ch != EOF && !isspace((unsigned char)ch))
    {
        if (ch == '#')
        {
            while (ch != '\n' && ch != EOF)
                ch = fgetc(fp);

            break;
        }

        if (len + 1 >= capacity)
            return 0;

        token[len++] = (char)ch;
        ch = fgetc(fp);
    }

    if (len == 0)
        return 0;

    token[len] = '\0';
    return 1;
}


/* Read an 8-bit binary PGM (P5) image. */
static int read_pgm(const char* filename, Image* img)
{
    FILE* fp = fopen(filename, "rb");

    char token[64];
    int width, height, maxval;
    size_t count;

    if (!fp)
        return 0;

    if (!read_token(fp, token, sizeof(token)) ||
        strcmp(token, "P5") != 0 ||
        !read_token(fp, token, sizeof(token)))
    {
        fclose(fp);
        return 0;
    }

    width = atoi(token);

    if (!read_token(fp, token, sizeof(token)))
    {
        fclose(fp);
        return 0;
    }

    height = atoi(token);

    if (!read_token(fp, token, sizeof(token)))
    {
        fclose(fp);
        return 0;
    }

    maxval = atoi(token);

    /* Validate dimensions and allocation size. */
    if (width <= 0 || height <= 0 ||
        maxval != 255 ||
        (size_t)width > SIZE_MAX / (size_t)height)
    {
        fclose(fp);
        return 0;
    }

    count = (size_t)width * height;

    img->data = malloc(count);

    if (!img->data)
    {
        fclose(fp);
        return 0;
    }

    if (fread(img->data, 1, count, fp) != count)
    {
        free(img->data);
        img->data = NULL;

        fclose(fp);
        return 0;
    }

    img->width = width;
    img->height = height;

    fclose(fp);
    return 1;
}


/* Write a 24-bit RGB image in binary PPM (P6) format. */
static int write_ppm(const char* filename, const Image* img)
{
    FILE* fp = fopen(filename, "wb");

    if (!fp)
        return 0;

    if (fprintf(fp, "P6\n%d %d\n255\n",
        img->width, img->height) < 0)
    {
        fclose(fp);
        return 0;
    }

    size_t count = (size_t)img->width * img->height * 3;

    int ok = fwrite(img->data, 1, count, fp) == count;

    if (fclose(fp) != 0)
        ok = 0;

    return ok;
}


/*
 * Convert grayscale PGM to RGB representation.
 * Each grayscale intensity is copied into R, G and B.
 */
static void grayscale_to_rgb(const Image* input, Image* output)
{
    int count = input->width * input->height;

    for (int i = 0; i < count; i++)
    {
        uint8_t gray = input->data[i];

        output->data[3 * i + 0] = gray;
        output->data[3 * i + 1] = gray;
        output->data[3 * i + 2] = gray;
    }
}


/*
 * Draw a red cross centered at (x,y).
 *
 * RGB = (255, 0, 0)
 * CROSS_RADIUS = 3 produces a 7-pixel-wide cross.
 */
static void draw_red_cross(Image* img, int x, int y)
{
    int w = img->width;
    int h = img->height;

    for (int d = -CROSS_RADIUS; d <= CROSS_RADIUS; d++)
    {
        /* Horizontal arm. */
        int px = x + d;

        if (px >= 0 && px < w)
        {
            size_t index = ((size_t)y * w + px) * 3;

            img->data[index + 0] = 255;
            img->data[index + 1] = 0;
            img->data[index + 2] = 0;
        }

        /* Vertical arm. */
        int py = y + d;

        if (py >= 0 && py < h)
        {
            size_t index = ((size_t)py * w + x) * 3;

            img->data[index + 0] = 255;
            img->data[index + 1] = 0;
            img->data[index + 2] = 0;
        }
    }
}


/*
 * Compute horizontal and vertical Sobel gradients.
 *
 * Sobel X:            Sobel Y:
 *
 *  -1  0  1           -1 -2 -1
 *  -2  0  2            0  0  0
 *  -1  0  1            1  2  1
 */
static void compute_gradients(const Image* img,
    float* Ix, float* Iy)
{
    int w = img->width;
    int h = img->height;

    static const int sobel_x[3][3] = {
        { -1, 0, 1 },
        { -2, 0, 2 },
        { -1, 0, 1 }
    };

    static const int sobel_y[3][3] = {
        { -1, -2, -1 },
        { 0,  0,  0 },
        { 1,  2,  1 }
    };

    for (int y = 1; y < h - 1; y++)
    {
        for (int x = 1; x < w - 1; x++)
        {
            float gx = 0.0f;
            float gy = 0.0f;

            for (int ky = -1; ky <= 1; ky++)
            {
                for (int kx = -1; kx <= 1; kx++)
                {
                    int pixel =
                        img->data[(y + ky) * w + (x + kx)];

                    gx += pixel * sobel_x[ky + 1][kx + 1];
                    gy += pixel * sobel_y[ky + 1][kx + 1];
                }
            }

            Ix[y * w + x] = gx;
            Iy[y * w + x] = gy;
        }
    }
}


/*
 * Compute Shi-Tomasi corner response over a 3x3 window.
 *
 * Structure tensor:
 *
 *     M = | A  B |    A = sum(Ix^2)
 *         | B  C |    B = sum(Ix*Iy)
 *                      C = sum(Iy^2)
 *
 * Response = minimum eigenvalue of M.
 */
static float compute_response(const float* Ix, const float* Iy, int x, int y, int w)
{
    float A = 0.0f;
    float B = 0.0f;
    float C = 0.0f;

    for (int dy = -1; dy <= 1; dy++)
    {
        for (int dx = -1; dx <= 1; dx++)
        {
            int index = (y + dy) * w + (x + dx);

            float gx = Ix[index];
            float gy = Iy[index];

            A += gx * gx;
            B += gx * gy;
            C += gy * gy;
        }
    }

    /*
     * lambda_1 = ((A+C) + sqrt((A-C)^2 + 4B^2)) / 2
     * lambda_2 = ((A+C) - sqrt((A-C)^2 + 4B^2)) / 2
     * lambda_min = ((A+C) - sqrt((A-C)^2 + 4B^2)) / 2
     */
    float trace = A + C;
    float diff = A - C;
    float discriminant = sqrtf(diff * diff + 4.0f * B * B);
    float lambda_min = 0.5f * (trace - discriminant);

    return fmaxf(lambda_min, 0.0f);
}


/* Sort corner candidates by response, strongest first. */
static int compare_corners(const void* a, const void* b)
{
    const Corner* c1 = (const Corner*)a;
    const Corner* c2 = (const Corner*)b;

    if (c1->response > c2->response)
        return -1;

    if (c1->response < c2->response)
        return 1;

    /* Deterministic ordering for equal responses. */
    if (c1->y != c2->y)
        return (c1->y < c2->y) ? -1 : 1;

    if (c1->x != c2->x)
        return (c1->x < c2->x) ? -1 : 1;

    return 0;
}


/*
 * Check whether candidate is sufficiently far from
 * previously selected corners.
 */
static int is_far_enough(const Corner* candidate, const Corner* selected, int selected_count)
{
    float min_dist_sq = (float)(MIN_DISTANCE * MIN_DISTANCE);

    for (int i = 0; i < selected_count; i++)
    {
        float dx = (float)candidate->x - selected[i].x;
        float dy = (float)candidate->y - selected[i].y;

        float dist_sq = dx * dx + dy * dy;

        if (dist_sq < min_dist_sq)
            return 0;
    }

    return 1;
}


/*
 * Detect Shi-Tomasi corners.
 *
 * 1. Compute Sobel gradients.
 * 2. Build minimum-eigenvalue response matrix.
 * 3. Apply quality threshold.
 * 4. Perform 3x3 Non-Maximum Suppression.
 * 5. Sort candidates by response.
 * 6. Enforce minimum distance.
 * 7. Draw red crosses on RGB output.
 */
static int detect_corners(const Image* input, Image* output)
{
    int w = input->width;
    int h = input->height;

    size_t count = (size_t)w * h;

    if (count > SIZE_MAX / 3 ||
        count > SIZE_MAX / sizeof(float) ||
        count > SIZE_MAX / sizeof(Corner))
        return -1;

    float* Ix = calloc(count, sizeof(float));
    float* Iy = calloc(count, sizeof(float));
    float* response = calloc(count, sizeof(float));

    Corner* candidates = malloc(count * sizeof(Corner));
    Corner* selected = malloc(count * sizeof(Corner));

    output->width = w;
    output->height = h;
    output->data = malloc(count * 3);

    if (!Ix || !Iy || !response ||
        !candidates || !selected || !output->data)
    {
        free(Ix);
        free(Iy);
        free(response);
        free(candidates);
        free(selected);
        free(output->data);

        output->data = NULL;
        return -1;
    }

    /* Initialize RGB output from grayscale input. */
    grayscale_to_rgb(input, output);

    compute_gradients(input, Ix, Iy);

    float max_response = 0.0f;

    /* Generate Shi-Tomasi response matrix. */
    for (int y = 2; y < h - 2; y++)
    {
        for (int x = 2; x < w - 2; x++)
        {
            float R = compute_response(Ix, Iy, x, y, w);

            response[y * w + x] = R;

            if (R > max_response)
                max_response = R;
        }
    }

    float threshold = QUALITY_LEVEL * max_response;

    int candidate_count = 0;

    /* Thresholding and 3x3 NMS. */
    for (int y = 3; y < h - 3; y++)
    {
        for (int x = 3; x < w - 3; x++)
        {
            float current = response[y * w + x];

            if (current <= threshold || current <= 0.0f)
                continue;

            int is_maximum = 1;

            for (int dy = -1; dy <= 1 && is_maximum; dy++)
            {
                for (int dx = -1; dx <= 1; dx++)
                {
                    if (dx == 0 && dy == 0)
                        continue;

                    float neighbor = response[(y + dy) * w + (x + dx)];

                    if (neighbor > current ||
                        (neighbor == current && (dy < 0 || (dy == 0 && dx < 0))))
                    {
                        is_maximum = 0;
                        break;
                    }
                }
            }

            if (is_maximum)
            {
                candidates[candidate_count].x = x;
                candidates[candidate_count].y = y;
                candidates[candidate_count].response = current;

                candidate_count++;
            }
        }
    }

    /* Process strongest corners first. */
    qsort(candidates, candidate_count, sizeof(Corner), compare_corners);

    int corner_count = 0;

    /* Reject candidates too close to stronger selected corners. */
    for (int i = 0; i < candidate_count; i++)
    {
        if (is_far_enough(&candidates[i], selected, corner_count))
        {
            selected[corner_count] = candidates[i];
            corner_count++;
        }
    }

    /* Draw markers only after corner selection is complete. */
    for (int i = 0; i < corner_count; i++)
    {
        draw_red_cross(output, selected[i].x, selected[i].y);
    }

    free(Ix);
    free(Iy);
    free(response);
    free(candidates);
    free(selected);

    return corner_count;
}


/* Read PGM, detect corners, and save RGB PPM output. */
int main(void)
{
    Image input = { 0 };
    Image output = { 0 };

    if (!read_pgm("input.pgm", &input))
    {
        fprintf(stderr, "Failed to read input PGM.\n");
        return 1;
    }

    int corners = detect_corners(&input, &output);

    if (corners < 0)
    {
        fprintf(stderr, "Corner detection failed.\n");

        free(input.data);
        return 1;
    }

    if (!write_ppm("output.ppm", &output))
    {
        fprintf(stderr, "Failed to write output PPM.\n");

        free(input.data);
        free(output.data);
        return 1;
    }

    printf("Detected corners: %d\n", corners);

    free(input.data);
    free(output.data);

    return 0;
}
