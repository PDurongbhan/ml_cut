/*----------------------------------------------------------------------------\
|  files: ML_CUT
||
||  description:
||   Finds the anatomical mid point of aligned femur/tibia by calculating the
||   intercondylar notch (in tibia) or the intercondylar fossa (femur) using
||   persistent homology.
||
||  input:
||   - Single mode: one solid bone mask
||   - Batch mode: a config file listing a base input directory + image list
||
||  output:
||   CSV file with suggested position of the plane for medial/lateral split.
||
||  author: Pholpat Durongbhan
||
||  date: 18.03.2021
||
||  modified:
||   29.01.2024, Pholpat Durongbhan, code cleanup for ICRGit
||   22.01.2026, Pholpat Durongbhan, cleanup + reimplement with AimIO for standalone operation.
||   22.01.2026, Pholpat Durongbhan, added batch/config mode + robust CSV output.
|\----------------------------------------------------------------------------*/

#include <cassert>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <filesystem>

#include "AimIO/AimIO.h"
#include "persistence1d.hpp"  // Do not modify.

#pragma warning(disable : 4996)

namespace fs = std::filesystem;

static const char* USAGE =
R"(USAGE:
  ML_CUT <file-in> [-o out.csv]
  ML_CUT <config.txt> [-o out.csv]

CONFIG FORMAT:
  First non-empty, non-comment line: input folder path
  Subsequent non-empty, non-comment lines: "<image>"

NOTES:
  - Lines starting with # or // are treated as comments
  - Output defaults to ML_CUT_RESULT.csv if -o not provided
)";

static inline std::string trim(const std::string& s) {
  const char* ws = " \t\r\n";
  const auto b = s.find_first_not_of(ws);
  if (b == std::string::npos) return "";
  const auto e = s.find_last_not_of(ws);
  return s.substr(b, e - b + 1);
}

static inline bool is_comment_or_empty(const std::string& line) {
  const std::string t = trim(line);
  if (t.empty()) return true;
  if (t.rfind("#", 0) == 0) return true;
  if (t.rfind("//", 0) == 0) return true;
  return false;
}

static bool parse_config(const fs::path& cfg_path, fs::path& base_dir, std::vector<std::string>& files, std::string& err) {
  std::ifstream in(cfg_path);
  if (!in) {
    err = "Could not open config file: " + cfg_path.string();
    return false;
  }

  std::string line;
  bool got_base = false;

  // Base directory
  while (std::getline(in, line)) {
    if (is_comment_or_empty(line)) continue;
    base_dir = fs::path(trim(line));
    got_base = true;
    break;
  }

  if (!got_base) {
    err = "Config file has no base directory line (first non-empty, non-comment line).";
    return false;
  }

  // Filenames
  while (std::getline(in, line)) {
    if (is_comment_or_empty(line)) continue;

    std::istringstream iss(line);
    std::string f;
    if (!(iss >> f)) {
      continue;
    }
    files.push_back(f);
  }

  if (files.empty()) {
    err = "No valid image filenames found in config file.";
    return false;
  }

  return true;
}

static bool compute_cut_position(const fs::path& infile, int& cut_pos_out, std::string& err, bool verbose) {
  // Create AimFile object.
  AimIO::AimFile inAim;
  inAim.filename = infile.string().c_str();

  // Read header.
  try {
    inAim.ReadImageInfo();
  } catch (...) {
    err = "Failed to read AIM header: " + infile.string();
    return false;
  }

  // Validate type.
  if (inAim.buffer_type != AimIO::AimFile::AIMFILE_TYPE_CHAR) {
    err = "AIM buffer_type is not AIMFILE_TYPE_CHAR: " + infile.string();
    return false;
  }

  // Read image data.
  size_t imsize = long_product(inAim.dimensions);
  std::vector<char> image_data(imsize);

  try {
    inAim.ReadImageData(image_data.data(), imsize);
  } catch (...) {
    err = "Failed to read AIM image data: " + infile.string();
    return false;
  }

  // Header fields.
  const int64_t dimx = inAim.dimensions[0];
  const int64_t dimy = inAim.dimensions[1];
  const int64_t dimz = inAim.dimensions[2];

  // (Offsets and elsize kept for compatibility / future use)
  (void)inAim.position[0];
  (void)inAim.position[1];
  (void)inAim.position[2];
  (void)inAim.element_size[0];

  if (dimx <= 0 || dimy <= 0 || dimz <= 0) {
    err = "Invalid image dimensions in header: " + infile.string();
    return false;
  }

  // Map 2D ============================================================================
  const size_t pixels_sizeYX = static_cast<size_t>(dimy) * static_cast<size_t>(dimx);
  std::vector<double> yx_map(pixels_sizeYX, 0.0);

  for (int64_t y = 0; y < dimy; ++y) {
    for (int64_t x = 0; x < dimx; ++x) {
      for (int64_t z = dimz; z-- > 0;) {
        const size_t idx = static_cast<size_t>(z) * static_cast<size_t>(dimx) * static_cast<size_t>(dimy)
                         + static_cast<size_t>(y) * static_cast<size_t>(dimx)
                         + static_cast<size_t>(x);
        const size_t midx = static_cast<size_t>(y) * static_cast<size_t>(dimx) + static_cast<size_t>(x);

        if (image_data[idx] != 0 && yx_map[midx] == 0.0) {
          yx_map[midx] = static_cast<double>(z);
          break;
        }
      }
    }
  }

  // Map 1D ============================================================================
  std::vector<float> y_map(static_cast<size_t>(dimy), 0.0f);

  const int64_t x_limit = static_cast<int64_t>(std::llround(static_cast<double>(dimx) * 0.55));
  for (int64_t y = 0; y < dimy; ++y) {
    double max_x = 0.0;
    const int64_t xmax = (x_limit < dimx) ? x_limit : dimx;
    for (int64_t x = 0; x < xmax; ++x) {
      const size_t midx = static_cast<size_t>(y) * static_cast<size_t>(dimx) + static_cast<size_t>(x);
      if (max_x <= yx_map[midx]) {
        max_x = yx_map[midx];
      }
    }
    y_map[static_cast<size_t>(y)] = static_cast<float>(max_x);
  }

  // Add margin ========================================================================
  const int margin = 100;
  std::vector<float> y_final(static_cast<size_t>(dimy), 0.0f);

  const double mid = static_cast<double>(dimy) / 2.0;
  for (int64_t y = 0; y < dimy; ++y) {
    const double yd = static_cast<double>(y);
    if (yd > mid - margin && yd < mid + margin) {
      y_final[static_cast<size_t>(y)] = y_map[static_cast<size_t>(y)] * 15.0f;
    } else {
      y_final[static_cast<size_t>(y)] = 0.0f;
    }
  }

  // Find local min ====================================================================
  p1d::Persistence1D p;
  if (!p.RunPersistence(y_final)) {
    err = "Persistence1D failed (empty/invalid input).";
    return false;
  }

  std::vector<p1d::TPairedExtrema> Extrema;
  p.GetPairedExtrema(Extrema, 10);

  if (Extrema.empty()) {
    err = "No paired extrema found above threshold (10).";
    return false;
  }

  // Select closest minimum to image midline ===========================================
  int cut_pos = -1;
  double best_diff = 1e30;

  for (const auto& ex : Extrema) {
    const double diff = std::fabs(static_cast<double>(ex.MinIndex) - mid);
    if (diff < best_diff) {
      best_diff = diff;
      cut_pos = ex.MinIndex;
    }
  }

  if (cut_pos < 0) {
    err = "Failed to determine cut position (unexpected extrema selection).";
    return false;
  }

  cut_pos_out = cut_pos;

  if (verbose) {
    std::cout << "Cut position : " << cut_pos_out << "\n";
  }

  return true;
}

static int run_single(const fs::path& infile, const fs::path& out_csv) {
  std::ofstream out(out_csv);
  if (!out) {
    std::cerr << "Error: could not open output CSV: " << out_csv << "\n";
    return 1;
  }

  out << "File name,cut position,Status,Error\n";

  int cut_pos = -1;
  std::string err;
  const bool ok = compute_cut_position(infile, cut_pos, err, /*verbose=*/true);

  out << infile.filename().string() << ",";
  if (ok) {
    out << cut_pos << ",OK,\n";
    return 0;
  } else {
    out << ",FAIL,\"" << err << "\"\n";
    std::cerr << "FAIL: " << err << "\n";
    return 2;
  }
}

static int run_config(const fs::path& cfg, const fs::path& out_csv) {
  fs::path base_dir;
  std::vector<std::string> files;
  std::string perr;

  if (!parse_config(cfg, base_dir, files, perr)) {
    std::cerr << "Error parsing config: " << perr << "\n";
    return 1;
  }

  std::ofstream out(out_csv);
  if (!out) {
    std::cerr << "Error: could not open output CSV: " << out_csv << "\n";
    return 1;
  }

  out << "File name,cut position,Status,Error\n";

  int failures = 0;
  std::cout << "Base directory: " << base_dir.string() << "\n";
  std::cout << "Files: " << files.size() << "\n";

  for (size_t i = 0; i < files.size(); ++i) {
    const fs::path f = base_dir / files[i];

    int cut_pos = -1;
    std::string err;
    const bool ok = compute_cut_position(f, cut_pos, err, /*verbose=*/false);

    out << fs::path(files[i]).filename().string() << ",";
    if (ok) {
      out << cut_pos << ",OK,\n";
    } else {
      ++failures;
      out << ",FAIL,\"" << err << "\"\n";
      std::cerr << "FAIL [" << (i + 1) << "/" << files.size() << "]: " << err << "\n";
    }
  }

  std::cout << "Done. Failures: " << failures << "\n";
  return (failures == 0) ? 0 : 2;
}

static inline bool ends_with_txt(const fs::path& p) {
  auto ext = p.extension().string();
  for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return ext == ".txt";
}

int main(int argc, char* argv[]) {
  if (argc < 2) {
    std::cout << USAGE;
    return 0;
  }

  fs::path out_csv = "ML_CUT_RESULT.csv";
  std::vector<std::string> positional;

  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    if (a == "-h" || a == "--help") {
      std::cout << USAGE;
      return 0;
    } else if (a == "-o" || a == "--out") {
      if (i + 1 >= argc) {
        std::cerr << "Error: missing value after " << a << "\n";
        return 1;
      }
      out_csv = fs::path(argv[++i]);
    } else {
      positional.push_back(a);
    }
  }

  if (positional.size() != 1) {
    std::cout << USAGE;
    return 1;
  }

  const fs::path arg = fs::path(positional[0]);

  // Disambiguation: 1 positional arg could be either an image (single mode)
  // or a config file (batch mode). Use extension-based detection.
  if (ends_with_txt(arg)) {
    return run_config(arg, out_csv);
  }

  return run_single(arg, out_csv);
}
