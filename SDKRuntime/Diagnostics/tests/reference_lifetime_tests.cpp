#include "../../../Editors/LevelEditor/Entry/StaticObject/ReferenceLifetime.h"
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>

static void Require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

struct Model
{
    std::string name;
    int references = 0;
    unsigned meshGeneration;
};

struct Library
{
    std::unordered_map<std::string, std::unique_ptr<Model>> models;
    unsigned generations = 0, evictions = 0;
    Model* Acquire(const std::string& name)
    {
        auto& model = models[name];
        if (!model) model.reset(new Model{name, 0, ++generations});
        ++model->references;
        return model.get();
    }
    void Release(Model*& model)
    {
        if (model && !--model->references)
        {
            models.erase(model->name);
            ++evictions;
        }
        model = nullptr;
    }
};

int main()
{
    try
    {
        Library library;
        Model* reference = library.Acquire("original");
        Model* weakSectorModel = reference;
        const auto generation = reference->meshGeneration;
        unsigned notifications = 0;
        auto release = [&](Model*& value) { library.Release(value); };
        for (unsigned i = 0; i < 1000; ++i)
        {
            ReferenceLifetime::Replace(reference, [&]() { return library.Acquire("original"); }, release,
                [&]() { ++notifications; });
            Require(reference == weakSectorModel && reference->meshGeneration == generation,
                "same-reference reload invalidated the sector mesh");
            Require(reference->references == 1 && library.evictions == 0, "same-reference reload evicted the live model");
        }
        Require(notifications == 0, "same-reference reload detached sector links");

        ReferenceLifetime::Replace(reference, [&]() { return library.Acquire("replacement"); }, release,
            [&]()
            {
                Require(reference == weakSectorModel && reference->references == 1 && library.evictions == 0,
                    "old model freed before sector links could be detached");
                weakSectorModel = nullptr;
                ++notifications;
            });
        Require(reference->name == "replacement" && library.evictions == 1 && notifications == 1,
            "model replacement failed");

        Model* beforeFailure = reference;
        try
        {
            ReferenceLifetime::Replace(reference, [&]() { return library.Acquire("failed"); }, release,
                []() { throw std::runtime_error("injected notification failure"); });
            Require(false, "injected failure swallowed");
        }
        catch (const std::runtime_error&) {}
        Require(reference == beforeFailure && reference->references == 1 && library.models.size() == 1,
            "failed notification lost the old model or leaked the replacement");

        ReferenceLifetime::Replace(reference, []() -> Model* { return nullptr; }, release,
            [&]() { Require(reference->name == "replacement", "failed load detached after freeing the old model"); });
        Require(!reference && library.models.empty(), "missing replacement leaked a model");
        std::cout << "PASS: 1000 same-reference reloads preserve sector mesh lifetime; replacement/missing-model/error paths release safely\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
