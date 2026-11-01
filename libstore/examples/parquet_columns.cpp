// What each column of a Parquet file costs: its size on disk and before compression, its
// encodings and its compression, summed over the row groups, from the file's metadata alone.
// For deciding what is worth storing, and how.
//
//   parquet_columns FILE...

#include <cstdint>
#include <exception>
#include <format>
#include <map>
#include <print>
#include <set>
#include <string>

#include <arrow/util/compression.h>
#include <parquet/file_reader.h>
#include <parquet/metadata.h>

int main(const int argc, char** argv) {
    if (argc < 2) {
        std::println(stderr, "usage: parquet_columns FILE...");
        return 2;
    }
    for (int arg = 1; arg < argc; ++arg) {
        try {
            const auto reader = parquet::ParquetFileReader::OpenFile(argv[arg]);
            const auto metadata = reader->metadata();
            struct Cost final {
                std::int64_t compressed = 0;
                std::int64_t uncompressed = 0;
                std::set<std::string> encodings;
                std::string codec;
            };
            std::map<int, Cost> costs;
            std::int64_t total = 0;
            for (int group = 0; group < metadata->num_row_groups(); ++group) {
                const auto row_group = metadata->RowGroup(group);
                for (int column = 0; column < row_group->num_columns(); ++column) {
                    const auto chunk = row_group->ColumnChunk(column);
                    Cost& cost = costs[column];
                    cost.compressed += chunk->total_compressed_size();
                    cost.uncompressed += chunk->total_uncompressed_size();
                    total += chunk->total_compressed_size();
                    for (const auto encoding: chunk->encodings()) {
                        cost.encodings.insert(parquet::EncodingToString(encoding));
                    }
                    cost.codec = arrow::util::Codec::GetCodecAsString(chunk->compression());
                }
            }
            std::println("{}: {} rows, {} row groups, {} bytes of column chunks", argv[arg], metadata->num_rows(), metadata->num_row_groups(), total);
            for (const auto& [column, cost]: costs) {
                std::string encodings;
                for (const auto& encoding: cost.encodings) {
                    encodings += encodings.empty() ? encoding : "," + encoding;
                }
                std::println("  {:<20} {:>10} bytes ({:5.1f}%), {:>10} uncompressed, {} {}", metadata->schema()->Column(column)->name(), cost.compressed,
                             total > 0 ? 100.0 * static_cast<double>(cost.compressed) / static_cast<double>(total) : 0.0, cost.uncompressed, cost.codec, encodings);
            }
        } catch (const std::exception& error) {
            std::println(stderr, "{}: {}", argv[arg], error.what());
            return 1;
        }
    }
    return 0;
}
