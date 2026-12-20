#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <limits.h>

#define PATCH_RADIUS 15
#define NUM_PAIRS 256
#define DESC_BYTES 32
#define MAX_CORNERS 200
#define CORNER_THRESHOLD 10000

typedef struct 
{
	int width;
	int height;
	uint8_t* data;
} Image;

typedef struct {
	int x;
	int y;
	int score;
} Corner;

typedef struct 
{
	int x1, y1;
	int x2, y2;
} PixelPair;

/* Fixed BRIEF sampling pattern */
PixelPair pairs[NUM_PAIRS];

//Read binary PGM (P5), 8-bit grayscale
int read_pgm(const char* filename, Image* img)
{
	FILE* fp = fopen(filename, "rb");
	if (!fp) return 0;

	char magic[3];

	if (fscanf(fp, "%2s", magic) != 1 ||
		strcmp(magic, "P5") != 0) 
	{
		fclose(fp);
		return 0;
	}

	/* Simple parser: assumes no PGM header comments */
	int maxval;

	if ((fscanf(fp, "%d %d %d", &img->width, &img->height, &maxval) != 3) ||
						(img->width <= 0) || (img->height <= 0) || (maxval != 255))
	{
		fclose(fp);
		return 0;
	}

	fgetc(fp);  /* Consume header separator */

	size_t size = (size_t)img->width * img->height;

	if (size / (size_t)img->width != (size_t)img->height) 
	{
		fclose(fp);
		return 0;
	}

	img->data = malloc(size);

	if (!img->data) 
	{
		fclose(fp);
		return 0;
	}

	if (fread(img->data, 1, size, fp) != size) 
	{
		free(img->data);
		img->data = NULL;
		fclose(fp);
		return 0;
	}

	fclose(fp);
	return 1;
}

 //Read grayscale pixel
int get_pixel(const Image* img, int x, int y)
{
	return img->data[y * img->width + x];
}

//Generate fixed random pixel pairs
//Same pattern must be used for both images.
void initialize_brief_pairs(void)
{
	srand(42);  /* Fixed seed */

	for (int i = 0; i < NUM_PAIRS; i++) 
	{
		pairs[i].x1 = rand() % 31 - 15;
		pairs[i].y1 = rand() % 31 - 15;

		pairs[i].x2 = rand() % 31 - 15;
		pairs[i].y2 = rand() % 31 - 15;
	}
}

//Generate 256-bit BRIEF descriptor
void compute_brief(const Image* img, int x, int y, uint8_t descriptor[DESC_BYTES])
{
	memset(descriptor, 0, DESC_BYTES);

	for (int i = 0; i < NUM_PAIRS; i++) 
	{

		int ax = x + pairs[i].x1;
		int ay = y + pairs[i].y1;

		int bx = x + pairs[i].x2;
		int by = y + pairs[i].y2;

		int intensity_a = get_pixel(img, ax, ay);
		int intensity_b = get_pixel(img, bx, by);

		if (intensity_a < intensity_b) 
		{
			descriptor[i / 8] |= (1u << (i % 8));
		}
	}
}

//Calculate Hamming distance
int hamming_distance(const uint8_t* a, const uint8_t* b)
{
	int distance = 0;

	for (int i = 0; i < DESC_BYTES; i++) 
	{
		uint8_t diff = a[i] ^ b[i];

		while (diff) 
		{
			distance += diff & 1;
			diff >>= 1;
		}
	}

	return distance;
}

//Simple corner score
//Measures intensity variation in X and Y.
int corner_score(const Image* img, int x, int y)
{
	int gx = get_pixel(img, x + 1, y) - get_pixel(img, x - 1, y);
	int gy = get_pixel(img, x, y + 1) - get_pixel(img, x, y - 1);

	return abs(gx) * abs(gy);
}

//Find strongest corners
//Keep at most MAX_CORNERS.
//Suppress nearby candidates.
int find_corners(const Image* img, Corner* corners)
{
	int count = 0;

	for (int y = PATCH_RADIUS + 1; y < img->height - PATCH_RADIUS - 1; y++)
	{
		for (int x = PATCH_RADIUS + 1; x < img->width - PATCH_RADIUS - 1; x++)
		{
			int score = corner_score(img, x, y);

			if (score < CORNER_THRESHOLD)
				continue;

			/* Local maximum in 3x3 neighborhood */
			int is_max = 1;
			for (int dy = -1; dy <= 1 && is_max; dy++) 
			{
				for (int dx = -1; dx <= 1; dx++) 
				{
					if (dx == 0 && dy == 0)
						continue;

					if (corner_score(img, x + dx, y + dy) > score)
					{
						is_max = 0;
						break;
					}
				}
			}

			if (!is_max)
				continue;

			/* Keep strongest MAX_CORNERS candidates */
			int pos = count;

			if (count == MAX_CORNERS) 
			{
				if (score <= corners[count - 1].score)
					continue;

				pos = count - 1;
			}
			else 
			{
				count++;
			}

			while ((pos > 0) && (corners[pos - 1].score < score))
			{

				if (pos < MAX_CORNERS)
					corners[pos] = corners[pos - 1];

				pos--;
			}

			corners[pos] = (Corner){ x, y, score };
		}
	}

	return count;
}

/* -------------------------------------------------
   Save RGB image with colored cross

   color = 0 : Blue
   color = 1 : Red
   ------------------------------------------------- */
int save_marked_ppm(const char* filename, const Image* img, int cx, int cy, int color)
{
	FILE* fp = fopen(filename, "wb");

	if (!fp)
		return 0;

	fprintf(fp, "P6\n%d %d\n255\n", img->width, img->height);

	for (int y = 0; y < img->height; y++) 
	{
		for (int x = 0; x < img->width; x++) 
		{
			uint8_t gray = get_pixel(img, x, y);

			uint8_t rgb[3] = { gray, gray, gray };

			int dx = abs(x - cx);
			int dy = abs(y - cy);

			/* Cross of radius 7 */
			if ((dx <= 7 && dy <= 1) || (dy <= 7 && dx <= 1))
			{
				if (color == 0) 
				{
					rgb[0] = 0;
					rgb[1] = 0;
					rgb[2] = 255;
				}
				else 
				{
					rgb[0] = 255;
					rgb[1] = 0;
					rgb[2] = 0;
				}
			}

			fwrite(rgb, 1, 3, fp);
		}
	}

	fclose(fp);
	return 1;
}

int main(void)
{
	Image reference = { 0 };
	Image target = { 0 };

	Corner ref_corners[MAX_CORNERS];
	Corner target_corners[MAX_CORNERS];

	uint8_t ref_descriptor[DESC_BYTES];
	uint8_t target_descriptor[DESC_BYTES];

	if (!read_pgm("reference.pgm", &reference)) 
	{
		printf("Failed to read reference.pgm\n");
		return 1;
	}

	if (!read_pgm("target.pgm", &target)) 
	{
		printf("Failed to read target.pgm\n");
		free(reference.data);
		return 1;
	}

	/* Step 1: Initialize BRIEF sampling pattern */
	initialize_brief_pairs();

	/* Step 2: Detect corners */
	int ref_count = find_corners(&reference, ref_corners);
	int target_count = find_corners(&target, target_corners);

	if (ref_count == 0 || target_count == 0) 
	{
		printf("No suitable corners found.\n");
		free(reference.data);
		free(target.data);
		return 1;
	}

	printf("Reference corners: %d\n", ref_count);
	printf("Target corners: %d\n", target_count);

	/* Step 3: Select strongest reference corner */
	Corner ref_point = ref_corners[0];

	//hard code it emporarily for testing
	compute_brief(&reference, ref_point.x, ref_point.y, ref_descriptor);

	/* Step 4: Find best matching target corner */
	int best_distance = INT_MAX;
	int best_index = -1;

	for (int i = 0; i < target_count; i++) 
	{
		Corner candidate = target_corners[i];

		compute_brief(&target, candidate.x, candidate.y, target_descriptor);

		int distance = hamming_distance(ref_descriptor, target_descriptor);
		if (distance < best_distance) 
		{
			best_distance = distance;
			best_index = i;
		}
	}

	Corner matched_point = target_corners[best_index];

	/* Step 5: Save marked images */
	int saved_ref = save_marked_ppm("reference_marked.ppm", &reference, ref_point.x, ref_point.y, 0);
	int saved_target = save_marked_ppm("target_matched.ppm", &target, matched_point.x, matched_point.y, 1);

	printf("\nReference point: (%d, %d)\n", ref_point.x, ref_point.y);
	printf("Matched point:   (%d, %d)\n", matched_point.x, matched_point.y);
	printf("Hamming distance: %d / 256\n", best_distance);

	if (!saved_ref || !saved_target)
		printf("Error saving output images.\n");

	free(reference.data);
	free(target.data);

	return (saved_ref && saved_target) ? 0 : 1;
}
