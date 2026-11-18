#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

// A small DEFLATE decoder (RFC 1951, after zlib's puff.c) for reading gzip or
// zlib server responses in the log-only menu-file check. Not fast; responses
// are small.
namespace np {

// The data starts with the gzip magic (1F 8B).
bool IsGzip(std::span<const uint8_t> p_Data);

// The data starts with a zlib header (deflate method, valid check bits).
bool IsZlib(std::span<const uint8_t> p_Data);

// The decompressed text of a gzip member or zlib stream (trailers are not
// checked), or empty when the data is neither, is malformed, or would
// decompress to more than p_MaxOutput bytes.
std::optional<std::string> Decompress(std::span<const uint8_t> p_Data, size_t p_MaxOutput);

} // namespace np
