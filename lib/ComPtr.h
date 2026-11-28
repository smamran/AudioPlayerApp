#pragma once

#include <utility>

// Minimal RAII wrapper for COM interface pointers.
template <typename T>
class ComPtr
{
public:
    ComPtr() = default;
    ~ComPtr() { reset(); }

    ComPtr (const ComPtr&) = delete;
    ComPtr& operator= (const ComPtr&) = delete;

    ComPtr (ComPtr&& other) noexcept : ptr_ (std::exchange (other.ptr_, nullptr)) {}
    ComPtr& operator= (ComPtr&& other) noexcept
    {
        if (this != &other)
        {
            reset();
            ptr_ = std::exchange (other.ptr_, nullptr);
        }
        return *this;
    }

    void reset() noexcept
    {
        if (ptr_ != nullptr)
        {
            ptr_->Release();
            ptr_ = nullptr;
        }
    }

    T* get() const noexcept { return ptr_; }
    T** put() noexcept
    {
        reset();
        return &ptr_;
    }

    T* operator->() const noexcept { return ptr_; }
    explicit operator bool() const noexcept { return ptr_ != nullptr; }

private:
    T* ptr_ = nullptr;
};
