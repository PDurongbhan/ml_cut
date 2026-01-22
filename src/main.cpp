/*----------------------------------------------------------------------------\
|  files: ML_CUT                                                            
||                                                                             
||  description:                                                               
||   Finds the anatomical mid point of aligned femur/tibia by calculating the
||   intercondylar notch (in tibia) or the intercondylar fossa (femur) using
||   persistent homology.						                              
||									                                          
||  input:  one solid bone mask	            		                      
||  output: text file with suggested position of the plane for medial/lateral split.    	      
||                                                                             
||  author: Pholpat Durongbhan                                                                   
||                                                                             
||  date: 18.03.2021                                                           
||                                                                             
||  modified:  29.01.2024, Pholpat Durongbhan, code cleanup for ICRGit
||             22.01.2026, Pholpat Durongbhan, cleanup + reimplement with AimIO for standalone operation.
|\----------------------------------------------------------------------------*/

#include <vector>
#include <fstream>
#include <iostream>
#include <cmath>
#include <cassert>

#include "AimIO/AimIO.h"
#include "persistence1d.hpp"
#pragma warning(disable : 4996)

#define USAGE \
"USAGE: ML_CUT file-in"

int main(int argc, char* argv[])
{
	
	int status;
	if(argc != 2) {
		printf(USAGE);
		exit(0);
	}
	char* infile = argv[1];
	

	// Create AimFile object.
	AimIO::AimFile inAim;
	
	// Read header.
	inAim.filename = infile;
	inAim.ReadImageInfo();
	
	// Create a buffer for the image 1 data.
	assert (inAim.buffer_type == AimIO::AimFile::AIMFILE_TYPE_CHAR);
	size_t imsize = long_product (inAim.dimensions);
	std::vector<char> image_data (imsize);

	// Read the image 1 data.
	inAim.ReadImageData (image_data.data(), imsize);
	printf("\nRead Aim image data: completed\n");
	
	// Read the image 1 header
	const int64_t dimx = inAim.dimensions[0];  // Num rows is a compile-time constant
	const int64_t dimy = inAim.dimensions[1];  // Num columns is a compile-time constant
   	const int64_t dimz = inAim.dimensions[2];  // Num slices is a compile-time constant
	const int64_t offsetx = inAim.position[0];
	const int64_t offsety = inAim.position[1];
	const int64_t offsetz = inAim.position[2];
	const float elsize = inAim.element_size[0];
	printf("\nRead Aim image header: completed\n");
	
	// Map 2D ============================================================================
    size_t pixels_sizeYX = dimy * dimx;
    std::vector<double> yx_map(pixels_sizeYX, 0);

    for (int y = 0; y < dimy; y++)
    {
        for (int x = 0; x < dimx; x++)
        {
            for (int z = dimz - 1; z >= 0; z--)
            {
                if (image_data[z * dimx * dimy + y * dimx + x] != 0 && yx_map[y * dimx + x] == 0)
                {
                    yx_map[y * dimx + x] = z;
                    break;
                }
            }
        }
    }
	// Map 1D ============================================================================
    std::vector<float> y_map(dimy, 0);

    for (int y = 0; y < dimy; y++)
    {
        int64_t max_x = 0;
        for (int x = 0; x < (int) round(dimx*0.55); x++)
        {
            if (max_x <= yx_map[y * dimx + x]) {
                max_x = yx_map[y * dimx + x];
            }
        }
        y_map[y] = (double)max_x;
    }
	// Add margin ========================================================================
    int margin = 100;
    std::vector<float> y_final(dimy, 0);
    for (int y = 0; y < dimy; y++) {
        if (y > (dimy / 2) - margin && y < (dimy / 2) + margin) {
            y_final[y] = (y_map[y] * 15);
        }
        else {
            y_final[y] = 0;
        }
    }

	// Find local min ====================================================================
    //Run persistence on data - this is the main call.
    p1d::Persistence1D p;
    p.RunPersistence(y_final);

    //Get all extrema with a persistence larger than 10.
    std::vector<p1d::TPairedExtrema> Extrema;
    p.GetPairedExtrema(Extrema, 10);

    // XF output =========================================================================
    int cut_pos;
    int persistence;
    //added for mouse
    int cut_pos_diff = dimy; //initial cutpos is the largest value - aka image size
    //Print all found pairs - pairs are sorted ascending wrt. persistence.
    for (std::vector<p1d::TPairedExtrema>::iterator it = Extrema.begin(); it != Extrema.end(); it++)
    {
        double diff = fabs((*it).MinIndex - (dimy / 2));
        if (diff < cut_pos_diff) {
            cut_pos = (*it).MinIndex;
            persistence = (*it).Persistence;
            cut_pos_diff = diff;
        }
    }
	
	std::cout << infile << std::endl;
    printf("Cut position  = %i\n", cut_pos);
    return EXIT_SUCCESS;
}