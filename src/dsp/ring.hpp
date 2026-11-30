#pragma once
// Tampons circulaires : une fenêtre glissante de capacité fixe.
//
// Pourquoi ? Garder « les N dernières trames » avec un std::vector et
// erase(begin()) décale tout le tableau à chaque trame : O(N). Ici, ajouter
// écrase la plus ancienne case : O(1), sans allocation après la construction.

#include <cstddef>
#include <vector>

namespace av::dsp {

// Valeurs scalaires (niveaux en dB, distances…).
template <class T>
class Ring {
public:
    explicit Ring(std::size_t capacity = 0, T fill = T{}) : data_(capacity, fill) {}

    void push(T value) {
        if (data_.empty()) return;
        data_[head_] = value;
        head_ = (head_ + 1) % data_.size();
        if (size_ < data_.size()) ++size_;
    }
    // i = 0 : le plus ancien ; i = size()-1 : le plus récent.
    const T& operator[](std::size_t i) const { return data_[(start() + i) % data_.size()]; }
    const T& back() const { return (*this)[size_ - 1]; }
    std::size_t size() const { return size_; }
    std::size_t capacity() const { return data_.size(); }
    void clear() { head_ = size_ = 0; }

    // Accès brut pour l'affichage (ImGui::PlotLines accepte un décalage) :
    // tableau complet + indice du plus ancien.
    const T* raw() const { return data_.data(); }
    std::size_t start() const { return size_ < data_.size() ? 0 : head_; }

private:
    std::vector<T> data_;
    std::size_t head_ = 0;  // prochaine case écrite
    std::size_t size_ = 0;
};

// Lignes de `dims` floats (trames de MFCC, énergies Mel…), stockées à plat.
class FrameRing {
public:
    FrameRing(std::size_t capacity, std::size_t dims) : dims_(dims), data_(capacity * dims, 0.0f), capacity_(capacity) {}

    float* push() {  // renvoie la case à remplir (écrase la plus ancienne)
        float* slot = &data_[head_ * dims_];
        head_ = (head_ + 1) % capacity_;
        if (size_ < capacity_) ++size_;
        return slot;
    }
    const float* row(std::size_t i) const {  // i = 0 : la plus ancienne
        const std::size_t start = size_ < capacity_ ? 0 : head_;
        return &data_[((start + i) % capacity_) * dims_];
    }
    std::size_t size() const { return size_; }
    std::size_t capacity() const { return capacity_; }
    std::size_t dims() const { return dims_; }
    void clear() { head_ = size_ = 0; }

private:
    std::size_t dims_;
    std::vector<float> data_;
    std::size_t capacity_;
    std::size_t head_ = 0;
    std::size_t size_ = 0;
};

}  // namespace av::dsp
