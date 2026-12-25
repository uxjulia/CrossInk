#pragma once

#include <ContentProtection.h>
#include <ZipDirectoryCache.h>

namespace freeink {
namespace content {

// As openProtectedBook(epubPath, err). Every open looks for an encryption
// manifest, which reads the book's whole ZIP directory; with `directory` that
// read is kept for the lookups that follow it.
std::unique_ptr<ContentDecryptor> openProtectedBook(const std::string& epubPath, std::string& err,
                                                    ZipDirectoryCache* directory);

}  // namespace content
}  // namespace freeink
