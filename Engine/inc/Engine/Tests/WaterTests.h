//
// Created by Monika on 09.12.2026.
//

#ifndef SR_ENGINE_TESTS_WATER_TESTS_H
#define SR_ENGINE_TESTS_WATER_TESTS_H

#include <Engine/stdInclude.h>

#include <Utils/Tests/TestManager.h>

namespace SR_CORE_NS::Tests {
    /// Симуляция воды на сетке: сохранение массы, падение, сообщающиеся сосуды, наклонная гравитация и грунт с долями клеток,
    /// резервуары и учёт обмена с ними, кривая объёма водоёма, пробуждение соседних блоков и засыпание, в том числе блоками
    /// по очереди и с тонким слоем на ровном грунте; изменение блока вне тика доходит до потребителя; тик не зависит от
    /// порядка блоков; масса блоков и водоёмы без потерь проходят хранилище и сохранение; вода в воздухе уходит из сетки
    /// одной каплей с той же массой.
    class WaterTest : public SR_UTILS_NS::ITestController {
        SR_CLASS()
    public:
        SR_UTILS_NS::TestExecutionResult Run() override;

    private:
        SR_NODISCARD bool TestFalling() const;
        SR_NODISCARD bool TestCommunicatingVessels() const;
        SR_NODISCARD bool TestTiltedGravity() const;
        SR_NODISCARD bool TestDeepTiltedBowl() const;
        SR_NODISCARD bool TestSleepingBlocks() const;
        SR_NODISCARD bool TestReservoir() const;
        SR_NODISCARD bool TestReservoirExchange() const;
        SR_NODISCARD bool TestWakeRequest() const;
        SR_NODISCARD bool TestSleep() const;
        SR_NODISCARD bool TestThinFilm() const;
        SR_NODISCARD bool TestExternalChange() const;
        SR_NODISCARD bool TestParallelOrder() const;
        SR_NODISCARD bool TestStore() const;
        SR_NODISCARD bool TestProjectileDetach() const;

    };
}

#endif //SR_ENGINE_TESTS_WATER_TESTS_H
