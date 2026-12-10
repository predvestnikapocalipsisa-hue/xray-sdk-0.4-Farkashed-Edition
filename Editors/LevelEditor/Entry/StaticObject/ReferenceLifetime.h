#pragma once

// Weak mesh pointers in sectors rely on a reference staying alive throughout
// replacement. Releasing first can evict and reload even the same asset.
namespace ReferenceLifetime
{
template<class Reference, class Acquire, class Release, class BeforeChange>
Reference* Replace(Reference*& current, Acquire acquire, Release release, BeforeChange beforeChange)
{
    Reference* replacement = acquire();
    try
    {
        if (current && current != replacement) beforeChange();
    }
    catch (...)
    {
        release(replacement);
        throw;
    }
    Reference* previous = current;
    current = replacement;
    release(previous);
    return current;
}
}
