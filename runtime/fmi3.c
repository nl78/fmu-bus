/* SPDX-License-Identifier: GPL-3.0-only AND LicenseRef-fmu-bus-runtime-exception (LICENSE.md, RUNTIME-EXCEPTION.md) */
#include <string.h>

#include "fmi3Functions.h"

#include "bus.h"

/*
 * FMI 3.0 entry points of the Bus Simulation FMU: Co-Simulation with Event Mode only. The functions of the other
 * interface types and of the capabilities the FMU does not have answer fmi3Error.
 *
 * State machine of FMI 3.0.2 (§2.3, §4.2): a function called in a state where it is not allowed answers fmi3Error,
 * and a function that answers fmi3Error moves the FMU to the state Terminated (§2.3.1), where only fmi3Reset,
 * fmi3FreeInstance, fmi3SetDebugLogging and the getters remain allowed.
 */

#define BUS(instance)       ((bus_t *)(instance))

#define UNSUPPORTED(instance, function)                                                                 \
    do {                                                                                                \
        if (instance) {                                                                                 \
            const logger_t *logger = &BUS(instance)->logger;                                            \
            LOGGER_ERROR("%s is not supported.", function);                                             \
            BUS(instance)->mode = BUS_MODE_TERMINATED;                                                  \
        }                                                                                               \
        return fmi3Error;                                                                               \
    } while (0)


/* A NULL instance answers fmi3Error, as an unusable one (fmi3Reset failed), with a message. */
#define CHECK_INSTANCE(instance, function)                                                              \
    do {                                                                                                \
        if (!(instance))                                                                                \
            return fmi3Error;                                                                           \
        if (BUS(instance)->unusable) {                                                                  \
            const logger_t *logger = &BUS(instance)->logger;                                            \
            LOGGER_ERROR("%s: the instance is unusable, fmi3Reset failed.", function);                  \
            return fmi3Error;                                                                           \
        }                                                                                               \
    } while (0)


#define IN(mode)            (1u << (mode))
#define ANY_MODE            (IN(BUS_MODE_INSTANTIATED) | IN(BUS_MODE_INITIALIZATION) | IN(BUS_MODE_EVENT) |         \
                             IN(BUS_MODE_STEP) | IN(BUS_MODE_TERMINATED))
#define GETTER_MODES        ANY_MODE

/* The function is allowed in the current state, or answers fmi3Error (and the FMU is Terminated). */
#define CHECK_MODE(instance, function, modes)                                                           \
    do {                                                                                                \
        if (!bus_mode_allowed(BUS(instance), function, modes))                                          \
            return fmi3Error;                                                                           \
    } while (0)

/* fmi3Error moves the FMU to Terminated. */
#define RETURN(instance, status)                                                                        \
    do {                                                                                                \
        const fmi3Status _status = (status);                                                            \
        if (_status == fmi3Error)                                                                       \
            BUS(instance)->mode = BUS_MODE_TERMINATED;                                                  \
        return _status;                                                                                 \
    } while (0)


/* Getters and setters of the types the FMU has no variable of. */
#define NO_VARIABLE(name)                                                                               \
    do {                                                                                                \
        (void)values; (void)nValues;                                                                    \
        CHECK_INSTANCE(instance, name);                                                                 \
        if (nValueReferences > 0) {                                                                     \
            const logger_t *logger = &BUS(instance)->logger;                                            \
            LOGGER_ERROR("%s: the FMU has no variable of this type (value reference %u).", name,        \
                         (unsigned)valueReferences[0]);                                                 \
            RETURN(instance, fmi3Error);                                                                \
        }                                                                                               \
        return fmi3OK;                                                                                  \
    } while (0)


/*----------------------------------------------------------------------------
                      C O M M O N   F U N C T I O N S
----------------------------------------------------------------------------*/

const char *fmi3GetVersion(void) {
    return fmi3Version;
}


fmi3Status fmi3SetDebugLogging(fmi3Instance instance, fmi3Boolean loggingOn, size_t nCategories,
                               const fmi3String categories[]) {
    bool events = (nCategories == 0);

    CHECK_INSTANCE(instance, "fmi3SetDebugLogging");
    for (size_t i = 0; i < nCategories; i += 1) {
        if (strcmp(categories[i], LOG_CATEGORY_EVENTS) == 0)
            events = true;
    }
    BUS(instance)->logger.debug = loggingOn && events;
    return fmi3OK;
}


fmi3Instance fmi3InstantiateModelExchange(fmi3String instanceName, fmi3String instantiationToken,
                                          fmi3String resourcePath, fmi3Boolean visible, fmi3Boolean loggingOn,
                                          fmi3InstanceEnvironment instanceEnvironment,
                                          fmi3LogMessageCallback logMessage) {
    (void)instanceName; (void)instantiationToken; (void)resourcePath; (void)visible; (void)loggingOn;
    if (logMessage)
        logMessage(instanceEnvironment, fmi3Error, LOG_CATEGORY_ERROR, "Model Exchange is not supported.");
    return NULL;
}


fmi3Instance fmi3InstantiateCoSimulation(fmi3String instanceName, fmi3String instantiationToken,
                                         fmi3String resourcePath, fmi3Boolean visible, fmi3Boolean loggingOn,
                                         fmi3Boolean eventModeUsed, fmi3Boolean earlyReturnAllowed,
                                         const fmi3ValueReference requiredIntermediateVariables[],
                                         size_t nRequiredIntermediateVariables,
                                         fmi3InstanceEnvironment instanceEnvironment,
                                         fmi3LogMessageCallback logMessage,
                                         fmi3IntermediateUpdateCallback intermediateUpdate) {
    (void)visible; (void)earlyReturnAllowed; (void)requiredIntermediateVariables;
    (void)nRequiredIntermediateVariables; (void)intermediateUpdate;

    /* The Tx_Clocks are countdown clocks: they tick in Event Mode only. */
    if (!eventModeUsed) {
        if (logMessage)
            logMessage(instanceEnvironment, fmi3Error, LOG_CATEGORY_ERROR,
                       "The Bus Simulation needs the Event Mode: eventModeUsed must be true.");
        return NULL;
    }

    return bus_new(instanceName, instantiationToken, resourcePath, instanceEnvironment, logMessage, loggingOn);
}


fmi3Instance fmi3InstantiateScheduledExecution(fmi3String instanceName, fmi3String instantiationToken,
                                               fmi3String resourcePath, fmi3Boolean visible, fmi3Boolean loggingOn,
                                               fmi3InstanceEnvironment instanceEnvironment,
                                               fmi3LogMessageCallback logMessage,
                                               fmi3ClockUpdateCallback clockUpdate,
                                               fmi3LockPreemptionCallback lockPreemption,
                                               fmi3UnlockPreemptionCallback unlockPreemption) {
    (void)instanceName; (void)instantiationToken; (void)resourcePath; (void)visible; (void)loggingOn;
    (void)clockUpdate; (void)lockPreemption; (void)unlockPreemption;
    if (logMessage)
        logMessage(instanceEnvironment, fmi3Error, LOG_CATEGORY_ERROR, "Scheduled Execution is not supported.");
    return NULL;
}


void fmi3FreeInstance(fmi3Instance instance) {
    bus_free(BUS(instance));
}


fmi3Status fmi3EnterInitializationMode(fmi3Instance instance, fmi3Boolean toleranceDefined, fmi3Float64 tolerance,
                                       fmi3Float64 startTime, fmi3Boolean stopTimeDefined, fmi3Float64 stopTime) {
    (void)toleranceDefined; (void)tolerance; (void)stopTimeDefined; (void)stopTime;
    CHECK_INSTANCE(instance, "fmi3EnterInitializationMode");
    CHECK_MODE(instance, "fmi3EnterInitializationMode", IN(BUS_MODE_INSTANTIATED));
    RETURN(instance, bus_enter_initialization(BUS(instance), startTime));
}


fmi3Status fmi3ExitInitializationMode(fmi3Instance instance) {
    CHECK_INSTANCE(instance, "fmi3ExitInitializationMode");
    CHECK_MODE(instance, "fmi3ExitInitializationMode", IN(BUS_MODE_INITIALIZATION));
    RETURN(instance, bus_exit_initialization(BUS(instance)));
}


fmi3Status fmi3EnterEventMode(fmi3Instance instance) {
    CHECK_INSTANCE(instance, "fmi3EnterEventMode");
    CHECK_MODE(instance, "fmi3EnterEventMode", IN(BUS_MODE_STEP));
    RETURN(instance, bus_enter_event_mode(BUS(instance)));
}


fmi3Status fmi3Terminate(fmi3Instance instance) {
    if (!instance)
        return fmi3Error;
    CHECK_MODE(instance, "fmi3Terminate", IN(BUS_MODE_EVENT) | IN(BUS_MODE_STEP));
    return bus_terminate(BUS(instance));
}


fmi3Status fmi3Reset(fmi3Instance instance) {
    if (!instance)
        return fmi3Error;
    return bus_reset(BUS(instance));
}


/*----------------------------------------------------------------------------
                    G E T T E R S   A N D   S E T T E R S
----------------------------------------------------------------------------*/

#define GETTER_NO_VARIABLE(function, type)                                                              \
    fmi3Status function(fmi3Instance instance, const fmi3ValueReference valueReferences[],              \
                        size_t nValueReferences, type values[], size_t nValues) {                       \
        NO_VARIABLE(#function);                                                                         \
    }

#define SETTER_NO_VARIABLE(function, type)                                                              \
    fmi3Status function(fmi3Instance instance, const fmi3ValueReference valueReferences[],              \
                        size_t nValueReferences, const type values[], size_t nValues) {                 \
        NO_VARIABLE(#function);                                                                         \
    }

GETTER_NO_VARIABLE(fmi3GetFloat32, fmi3Float32)
GETTER_NO_VARIABLE(fmi3GetInt8, fmi3Int8)
GETTER_NO_VARIABLE(fmi3GetUInt8, fmi3UInt8)
GETTER_NO_VARIABLE(fmi3GetInt16, fmi3Int16)
GETTER_NO_VARIABLE(fmi3GetUInt16, fmi3UInt16)
GETTER_NO_VARIABLE(fmi3GetUInt32, fmi3UInt32)
GETTER_NO_VARIABLE(fmi3GetInt64, fmi3Int64)
GETTER_NO_VARIABLE(fmi3GetUInt64, fmi3UInt64)
GETTER_NO_VARIABLE(fmi3GetString, fmi3String)

SETTER_NO_VARIABLE(fmi3SetFloat32, fmi3Float32)
SETTER_NO_VARIABLE(fmi3SetFloat64, fmi3Float64)
SETTER_NO_VARIABLE(fmi3SetInt8, fmi3Int8)
SETTER_NO_VARIABLE(fmi3SetUInt8, fmi3UInt8)
SETTER_NO_VARIABLE(fmi3SetInt16, fmi3Int16)
SETTER_NO_VARIABLE(fmi3SetUInt16, fmi3UInt16)
SETTER_NO_VARIABLE(fmi3SetUInt32, fmi3UInt32)
SETTER_NO_VARIABLE(fmi3SetInt64, fmi3Int64)
SETTER_NO_VARIABLE(fmi3SetUInt64, fmi3UInt64)
SETTER_NO_VARIABLE(fmi3SetBoolean, fmi3Boolean)
SETTER_NO_VARIABLE(fmi3SetString, fmi3String)


fmi3Status fmi3GetInt32(fmi3Instance instance, const fmi3ValueReference valueReferences[], size_t nValueReferences,
                        fmi3Int32 values[], size_t nValues) {
    CHECK_INSTANCE(instance, "fmi3GetInt32");
    CHECK_MODE(instance, "fmi3GetInt32", GETTER_MODES);
    if (nValues < nValueReferences)
        RETURN(instance, fmi3Error);
    for (size_t i = 0; i < nValueReferences; i += 1) {
        if (bus_get_int32(BUS(instance), valueReferences[i], &values[i]) != fmi3OK)
            RETURN(instance, fmi3Error);
    }
    return fmi3OK;
}


fmi3Status fmi3GetFloat64(fmi3Instance instance, const fmi3ValueReference valueReferences[], size_t nValueReferences,
                          fmi3Float64 values[], size_t nValues) {
    CHECK_INSTANCE(instance, "fmi3GetFloat64");
    CHECK_MODE(instance, "fmi3GetFloat64", GETTER_MODES);
    if (nValues < nValueReferences)
        RETURN(instance, fmi3Error);
    for (size_t i = 0; i < nValueReferences; i += 1) {
        if (bus_get_float64(BUS(instance), valueReferences[i], &values[i]) != fmi3OK)
            RETURN(instance, fmi3Error);
    }
    return fmi3OK;
}


fmi3Status fmi3GetBoolean(fmi3Instance instance, const fmi3ValueReference valueReferences[], size_t nValueReferences,
                          fmi3Boolean values[], size_t nValues) {
    CHECK_INSTANCE(instance, "fmi3GetBoolean");
    CHECK_MODE(instance, "fmi3GetBoolean", GETTER_MODES);
    if (nValues < nValueReferences)
        RETURN(instance, fmi3Error);
    for (size_t i = 0; i < nValueReferences; i += 1) {
        if (bus_get_boolean(BUS(instance), valueReferences[i], &values[i]) != fmi3OK)
            RETURN(instance, fmi3Error);
    }
    return fmi3OK;
}


fmi3Status fmi3SetInt32(fmi3Instance instance, const fmi3ValueReference valueReferences[], size_t nValueReferences,
                        const fmi3Int32 values[], size_t nValues) {
    CHECK_INSTANCE(instance, "fmi3SetInt32");
    CHECK_MODE(instance, "fmi3SetInt32", IN(BUS_MODE_INSTANTIATED) | IN(BUS_MODE_INITIALIZATION) | IN(BUS_MODE_EVENT));
    if (nValues < nValueReferences)
        RETURN(instance, fmi3Error);
    for (size_t i = 0; i < nValueReferences; i += 1) {
        if (bus_set_int32(BUS(instance), valueReferences[i], values[i]) != fmi3OK)
            RETURN(instance, fmi3Error);
    }
    return fmi3OK;
}


fmi3Status fmi3GetBinary(fmi3Instance instance, const fmi3ValueReference valueReferences[], size_t nValueReferences,
                         size_t valueSizes[], fmi3Binary values[], size_t nValues) {
    CHECK_INSTANCE(instance, "fmi3GetBinary");
    CHECK_MODE(instance, "fmi3GetBinary", GETTER_MODES);
    if (nValues < nValueReferences)
        RETURN(instance, fmi3Error);
    for (size_t i = 0; i < nValueReferences; i += 1) {
        if (bus_get_binary(BUS(instance), valueReferences[i], &values[i], &valueSizes[i]) != fmi3OK)
            RETURN(instance, fmi3Error);
    }
    return fmi3OK;
}


fmi3Status fmi3SetBinary(fmi3Instance instance, const fmi3ValueReference valueReferences[], size_t nValueReferences,
                         const size_t valueSizes[], const fmi3Binary values[], size_t nValues) {
    CHECK_INSTANCE(instance, "fmi3SetBinary");
    CHECK_MODE(instance, "fmi3SetBinary", IN(BUS_MODE_INITIALIZATION) | IN(BUS_MODE_EVENT));
    if (nValues < nValueReferences)
        RETURN(instance, fmi3Error);
    for (size_t i = 0; i < nValueReferences; i += 1) {
        if (bus_set_binary(BUS(instance), valueReferences[i], values[i], valueSizes[i]) != fmi3OK)
            RETURN(instance, fmi3Error);
    }
    return fmi3OK;
}


fmi3Status fmi3GetClock(fmi3Instance instance, const fmi3ValueReference valueReferences[], size_t nValueReferences,
                        fmi3Clock values[]) {
    (void)values;
    CHECK_INSTANCE(instance, "fmi3GetClock");
    CHECK_MODE(instance, "fmi3GetClock", IN(BUS_MODE_EVENT));
    if (nValueReferences > 0) {
        const logger_t *logger = &BUS(instance)->logger;
        LOGGER_ERROR("fmi3GetClock: the FMU has no output clock (value reference %u).", (unsigned)valueReferences[0]);
        RETURN(instance, fmi3Error);
    }
    return fmi3OK;
}


fmi3Status fmi3SetClock(fmi3Instance instance, const fmi3ValueReference valueReferences[], size_t nValueReferences,
                        const fmi3Clock values[]) {
    CHECK_INSTANCE(instance, "fmi3SetClock");
    CHECK_MODE(instance, "fmi3SetClock", IN(BUS_MODE_EVENT));
    for (size_t i = 0; i < nValueReferences; i += 1) {
        if (bus_set_clock(BUS(instance), valueReferences[i], values[i]) != fmi3OK)
            RETURN(instance, fmi3Error);
    }
    return fmi3OK;
}


/*----------------------------------------------------------------------------
          D E P E N D E N C I E S ,   S T A T E ,   D E R I V A T I V E S
----------------------------------------------------------------------------*/

fmi3Status fmi3GetNumberOfVariableDependencies(fmi3Instance instance, fmi3ValueReference valueReference,
                                               size_t *nDependencies) {
    (void)valueReference; (void)nDependencies;
    UNSUPPORTED(instance, "fmi3GetNumberOfVariableDependencies");
}

fmi3Status fmi3GetVariableDependencies(fmi3Instance instance, fmi3ValueReference dependent,
                                       size_t elementIndicesOfDependent[], fmi3ValueReference independents[],
                                       size_t elementIndicesOfIndependents[], fmi3DependencyKind dependencyKinds[],
                                       size_t nDependencies) {
    (void)dependent; (void)elementIndicesOfDependent; (void)independents; (void)elementIndicesOfIndependents;
    (void)dependencyKinds; (void)nDependencies;
    UNSUPPORTED(instance, "fmi3GetVariableDependencies");
}

fmi3Status fmi3GetFMUState(fmi3Instance instance, fmi3FMUState *FMUState) {
    (void)FMUState;
    UNSUPPORTED(instance, "fmi3GetFMUState");
}

fmi3Status fmi3SetFMUState(fmi3Instance instance, fmi3FMUState FMUState) {
    (void)FMUState;
    UNSUPPORTED(instance, "fmi3SetFMUState");
}

fmi3Status fmi3FreeFMUState(fmi3Instance instance, fmi3FMUState *FMUState) {
    (void)FMUState;
    UNSUPPORTED(instance, "fmi3FreeFMUState");
}

fmi3Status fmi3SerializedFMUStateSize(fmi3Instance instance, fmi3FMUState FMUState, size_t *size) {
    (void)FMUState; (void)size;
    UNSUPPORTED(instance, "fmi3SerializedFMUStateSize");
}

fmi3Status fmi3SerializeFMUState(fmi3Instance instance, fmi3FMUState FMUState, fmi3Byte serializedState[],
                                 size_t size) {
    (void)FMUState; (void)serializedState; (void)size;
    UNSUPPORTED(instance, "fmi3SerializeFMUState");
}

fmi3Status fmi3DeserializeFMUState(fmi3Instance instance, const fmi3Byte serializedState[], size_t size,
                                   fmi3FMUState *FMUState) {
    (void)serializedState; (void)size; (void)FMUState;
    UNSUPPORTED(instance, "fmi3DeserializeFMUState");
}

fmi3Status fmi3GetDirectionalDerivative(fmi3Instance instance, const fmi3ValueReference unknowns[], size_t nUnknowns,
                                        const fmi3ValueReference knowns[], size_t nKnowns, const fmi3Float64 seed[],
                                        size_t nSeed, fmi3Float64 sensitivity[], size_t nSensitivity) {
    (void)unknowns; (void)nUnknowns; (void)knowns; (void)nKnowns; (void)seed; (void)nSeed; (void)sensitivity;
    (void)nSensitivity;
    UNSUPPORTED(instance, "fmi3GetDirectionalDerivative");
}

fmi3Status fmi3GetAdjointDerivative(fmi3Instance instance, const fmi3ValueReference unknowns[], size_t nUnknowns,
                                    const fmi3ValueReference knowns[], size_t nKnowns, const fmi3Float64 seed[],
                                    size_t nSeed, fmi3Float64 sensitivity[], size_t nSensitivity) {
    (void)unknowns; (void)nUnknowns; (void)knowns; (void)nKnowns; (void)seed; (void)nSeed; (void)sensitivity;
    (void)nSensitivity;
    UNSUPPORTED(instance, "fmi3GetAdjointDerivative");
}

fmi3Status fmi3EnterConfigurationMode(fmi3Instance instance) {
    UNSUPPORTED(instance, "fmi3EnterConfigurationMode");
}

fmi3Status fmi3ExitConfigurationMode(fmi3Instance instance) {
    UNSUPPORTED(instance, "fmi3ExitConfigurationMode");
}


/*----------------------------------------------------------------------------
                              C L O C K S
----------------------------------------------------------------------------*/

fmi3Status fmi3GetIntervalDecimal(fmi3Instance instance, const fmi3ValueReference valueReferences[],
                                  size_t nValueReferences, fmi3Float64 intervals[],
                                  fmi3IntervalQualifier qualifiers[]) {
    CHECK_INSTANCE(instance, "fmi3GetIntervalDecimal");
    CHECK_MODE(instance, "fmi3GetIntervalDecimal", IN(BUS_MODE_INITIALIZATION) | IN(BUS_MODE_EVENT));
    for (size_t i = 0; i < nValueReferences; i += 1) {
        if (bus_get_interval(BUS(instance), valueReferences[i], &intervals[i], &qualifiers[i]) != fmi3OK)
            RETURN(instance, fmi3Error);
    }
    return fmi3OK;
}

fmi3Status fmi3GetIntervalFraction(fmi3Instance instance, const fmi3ValueReference valueReferences[],
                                   size_t nValueReferences, fmi3UInt64 counters[], fmi3UInt64 resolutions[],
                                   fmi3IntervalQualifier qualifiers[]) {
    (void)valueReferences; (void)nValueReferences; (void)counters; (void)resolutions; (void)qualifiers;
    UNSUPPORTED(instance, "fmi3GetIntervalFraction");
}

fmi3Status fmi3GetShiftDecimal(fmi3Instance instance, const fmi3ValueReference valueReferences[],
                               size_t nValueReferences, fmi3Float64 shifts[]) {
    (void)valueReferences; (void)nValueReferences; (void)shifts;
    UNSUPPORTED(instance, "fmi3GetShiftDecimal");
}

fmi3Status fmi3GetShiftFraction(fmi3Instance instance, const fmi3ValueReference valueReferences[],
                                size_t nValueReferences, fmi3UInt64 counters[], fmi3UInt64 resolutions[]) {
    (void)valueReferences; (void)nValueReferences; (void)counters; (void)resolutions;
    UNSUPPORTED(instance, "fmi3GetShiftFraction");
}

fmi3Status fmi3SetIntervalDecimal(fmi3Instance instance, const fmi3ValueReference valueReferences[],
                                  size_t nValueReferences, const fmi3Float64 intervals[]) {
    (void)valueReferences; (void)nValueReferences; (void)intervals;
    UNSUPPORTED(instance, "fmi3SetIntervalDecimal");
}

fmi3Status fmi3SetIntervalFraction(fmi3Instance instance, const fmi3ValueReference valueReferences[],
                                   size_t nValueReferences, const fmi3UInt64 counters[],
                                   const fmi3UInt64 resolutions[]) {
    (void)valueReferences; (void)nValueReferences; (void)counters; (void)resolutions;
    UNSUPPORTED(instance, "fmi3SetIntervalFraction");
}

fmi3Status fmi3SetShiftDecimal(fmi3Instance instance, const fmi3ValueReference valueReferences[],
                               size_t nValueReferences, const fmi3Float64 shifts[]) {
    (void)valueReferences; (void)nValueReferences; (void)shifts;
    UNSUPPORTED(instance, "fmi3SetShiftDecimal");
}

fmi3Status fmi3SetShiftFraction(fmi3Instance instance, const fmi3ValueReference valueReferences[],
                                size_t nValueReferences, const fmi3UInt64 counters[],
                                const fmi3UInt64 resolutions[]) {
    (void)valueReferences; (void)nValueReferences; (void)counters; (void)resolutions;
    UNSUPPORTED(instance, "fmi3SetShiftFraction");
}

fmi3Status fmi3EvaluateDiscreteStates(fmi3Instance instance) {
    UNSUPPORTED(instance, "fmi3EvaluateDiscreteStates");
}

fmi3Status fmi3UpdateDiscreteStates(fmi3Instance instance, fmi3Boolean *discreteStatesNeedUpdate,
                                    fmi3Boolean *terminateSimulation, fmi3Boolean *nominalsOfContinuousStatesChanged,
                                    fmi3Boolean *valuesOfContinuousStatesChanged, fmi3Boolean *nextEventTimeDefined,
                                    fmi3Float64 *nextEventTime) {
    CHECK_INSTANCE(instance, "fmi3UpdateDiscreteStates");
    CHECK_MODE(instance, "fmi3UpdateDiscreteStates", IN(BUS_MODE_EVENT));
    *discreteStatesNeedUpdate = fmi3False;
    *terminateSimulation = fmi3False;
    *nominalsOfContinuousStatesChanged = fmi3False;
    *valuesOfContinuousStatesChanged = fmi3False;
    *nextEventTimeDefined = fmi3False;          /* the time events are the ticks of the Tx_Clocks */
    *nextEventTime = 0.0;
    RETURN(instance, bus_update_discrete_states(BUS(instance)));
}


/*----------------------------------------------------------------------------
                 M O D E L   E X C H A N G E   F U N C T I O N S
----------------------------------------------------------------------------*/

fmi3Status fmi3EnterContinuousTimeMode(fmi3Instance instance) {
    UNSUPPORTED(instance, "fmi3EnterContinuousTimeMode");
}

fmi3Status fmi3CompletedIntegratorStep(fmi3Instance instance, fmi3Boolean noSetFMUStatePriorToCurrentPoint,
                                       fmi3Boolean *enterEventMode, fmi3Boolean *terminateSimulation) {
    (void)noSetFMUStatePriorToCurrentPoint; (void)enterEventMode; (void)terminateSimulation;
    UNSUPPORTED(instance, "fmi3CompletedIntegratorStep");
}

fmi3Status fmi3SetTime(fmi3Instance instance, fmi3Float64 time) {
    (void)time;
    UNSUPPORTED(instance, "fmi3SetTime");
}

fmi3Status fmi3SetContinuousStates(fmi3Instance instance, const fmi3Float64 continuousStates[],
                                   size_t nContinuousStates) {
    (void)continuousStates; (void)nContinuousStates;
    UNSUPPORTED(instance, "fmi3SetContinuousStates");
}

fmi3Status fmi3GetContinuousStateDerivatives(fmi3Instance instance, fmi3Float64 derivatives[],
                                             size_t nContinuousStates) {
    (void)derivatives; (void)nContinuousStates;
    UNSUPPORTED(instance, "fmi3GetContinuousStateDerivatives");
}

fmi3Status fmi3GetEventIndicators(fmi3Instance instance, fmi3Float64 eventIndicators[], size_t nEventIndicators) {
    (void)eventIndicators; (void)nEventIndicators;
    UNSUPPORTED(instance, "fmi3GetEventIndicators");
}

fmi3Status fmi3GetContinuousStates(fmi3Instance instance, fmi3Float64 continuousStates[], size_t nContinuousStates) {
    (void)continuousStates; (void)nContinuousStates;
    UNSUPPORTED(instance, "fmi3GetContinuousStates");
}

fmi3Status fmi3GetNominalsOfContinuousStates(fmi3Instance instance, fmi3Float64 nominals[],
                                             size_t nContinuousStates) {
    (void)nominals; (void)nContinuousStates;
    UNSUPPORTED(instance, "fmi3GetNominalsOfContinuousStates");
}

fmi3Status fmi3GetNumberOfEventIndicators(fmi3Instance instance, size_t *nEventIndicators) {
    (void)nEventIndicators;
    UNSUPPORTED(instance, "fmi3GetNumberOfEventIndicators");
}

fmi3Status fmi3GetNumberOfContinuousStates(fmi3Instance instance, size_t *nContinuousStates) {
    (void)nContinuousStates;
    UNSUPPORTED(instance, "fmi3GetNumberOfContinuousStates");
}


/*----------------------------------------------------------------------------
                  C O - S I M U L A T I O N   F U N C T I O N S
----------------------------------------------------------------------------*/

fmi3Status fmi3EnterStepMode(fmi3Instance instance) {
    CHECK_INSTANCE(instance, "fmi3EnterStepMode");
    CHECK_MODE(instance, "fmi3EnterStepMode", IN(BUS_MODE_EVENT));
    RETURN(instance, bus_enter_step_mode(BUS(instance)));
}

fmi3Status fmi3GetOutputDerivatives(fmi3Instance instance, const fmi3ValueReference valueReferences[],
                                    size_t nValueReferences, const fmi3Int32 orders[], fmi3Float64 values[],
                                    size_t nValues) {
    (void)valueReferences; (void)nValueReferences; (void)orders; (void)values; (void)nValues;
    UNSUPPORTED(instance, "fmi3GetOutputDerivatives");
}

fmi3Status fmi3DoStep(fmi3Instance instance, fmi3Float64 currentCommunicationPoint,
                      fmi3Float64 communicationStepSize, fmi3Boolean noSetFMUStatePriorToCurrentPoint,
                      fmi3Boolean *eventHandlingNeeded, fmi3Boolean *terminateSimulation, fmi3Boolean *earlyReturn,
                      fmi3Float64 *lastSuccessfulTime) {
    (void)noSetFMUStatePriorToCurrentPoint;
    CHECK_INSTANCE(instance, "fmi3DoStep");
    CHECK_MODE(instance, "fmi3DoStep", IN(BUS_MODE_STEP));
    *terminateSimulation = fmi3False;
    *earlyReturn = fmi3False;
    RETURN(instance, bus_do_step(BUS(instance), currentCommunicationPoint, communicationStepSize,
                                 eventHandlingNeeded, lastSuccessfulTime));
}

fmi3Status fmi3ActivateModelPartition(fmi3Instance instance, fmi3ValueReference clockReference,
                                      fmi3Float64 activationTime) {
    (void)clockReference; (void)activationTime;
    UNSUPPORTED(instance, "fmi3ActivateModelPartition");
}
