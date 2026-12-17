package ai.nuxie.unreal

import org.json.JSONObject

/** Reserved replies, checkout requests, and standalone callbacks cannot sit behind observational events. */
internal class NuxieOutbox {
  private data class StandaloneEventEntry(
    val message: String,
    val sessionId: String?,
    val isAwaitedOrStore: Boolean,
  )

  private val standaloneMethods = setOf(
    "nuxPreload", "nuxPresent", "nuxUpdateResources", "nuxSetColorScheme",
    "nuxUpdateHandlers", "nuxDismiss", "nuxDetach", "completeNuxExternCall",
    "completeNuxStoreProduct", "completeNuxStoreHas", "completeNuxStoreStatus",
  )
  private val admittedCloud = mutableMapOf<String, String>()
  private val admittedStandalone = mutableMapOf<String, String>()
  private val replies = linkedMapOf<String, String>()
  private val checkout = ArrayDeque<String>()
  private val standaloneEvents = ArrayDeque<StandaloneEventEntry>()
  private val standaloneOutcomes = ArrayDeque<String>()
  private val closedStandaloneSessions = ArrayDeque<String>()
  private val closedStandaloneSessionSet = HashSet<String>()
  private val events = ArrayDeque<String>()
  private var features: String? = null
  private var overflow: String? = null

  @Synchronized fun admit(id: String, method: String = "query"): Boolean {
    if (id in admittedCloud || id in admittedStandalone) return false
    if (method in standaloneMethods) {
      val capacity = when (method) {
        "nuxDetach" -> 132
        "completeNuxExternCall", "completeNuxStoreProduct", "completeNuxStoreHas", "completeNuxStoreStatus" -> 128
        else -> 64
      }
      if (admittedStandalone.size >= capacity) return false
      admittedStandalone[id] = method
      return true
    }
    val capacity = when (method) {
      "configure", "shutdown", "identify", "reset" -> 132
      "completePurchase", "completeRestore" -> 128
      else -> 64
    }
    if (admittedCloud.size >= capacity) return false
    admittedCloud[id] = method
    return true
  }

  @Synchronized fun cancelAdmission(id: String) {
    admittedCloud.remove(id)
    admittedStandalone.remove(id)
  }

  @Synchronized fun offer(message: String): Boolean {
    val envelope = JSONObject(message)
    if (envelope.has("requestId")) {
      val id = envelope.getString("requestId")
      if ((id !in admittedCloud && id !in admittedStandalone) || id in replies) return false
      if (admittedCloud[id] == "shutdown" && !envelope.has("error")) {
        val preservedReplies = replies.filterKeys { it in admittedStandalone }
        admittedCloud.clear(); admittedCloud[id] = "shutdown"
        replies.clear(); replies.putAll(preservedReplies)
        checkout.clear(); events.clear(); features = null; overflow = null
      }
      replies[id] = message
    } else if (envelope.optBoolean("standalone", false)) {
      val name = envelope.optString("name")
      val payload = envelope.optJSONObject("payload")
      val sessionId = payload?.optString("sessionId")?.takeIf { it.isNotEmpty() }
      if (name == "nuxOutcome") {
        // Fence closed sessions against late awaited/store callbacks and purge
        // any already-queued awaited store/extern requests for this session
        // while preserving fire-and-forget send callbacks.
        if (sessionId != null) {
          if (closedStandaloneSessionSet.add(sessionId)) {
            closedStandaloneSessions.addLast(sessionId)
            while (closedStandaloneSessions.size > 256) {
              closedStandaloneSessionSet.remove(closedStandaloneSessions.removeFirst())
            }
          }
          standaloneEvents.removeAll { it.sessionId == sessionId && it.isAwaitedOrStore }
        }
        // Reserve unbounded terminal outcome delivery so a burst of extern
        // events can never drop a session's final outcome.
        standaloneOutcomes.addLast(message)
      } else {
        val isAwaitedOrStore = name == "nuxStoreRequest" || (
          name == "nuxExternCall" && payload != null &&
            if (payload.has("awaited")) payload.optBoolean("awaited", false)
            else payload.optString("kind") == "source"
        )
        if (isAwaitedOrStore && sessionId != null && sessionId in closedStandaloneSessionSet) {
          return true
        }
        if (standaloneEvents.size >= 256) return false
        standaloneEvents.addLast(StandaloneEventEntry(message, sessionId, isAwaitedOrStore))
      }
    } else when (envelope.optString("name")) {
      "purchase", "restore" -> {
        if (checkout.size >= 64) return false
        checkout.addLast(message)
      }
      "features" -> features = message
      else -> {
        if (events.size >= 256) {
          events.removeFirst()
          overflow = JSONObject().put("session", envelope.getString("session"))
            .put("name", "overflow").put("identityGeneration", envelope.getString("identityGeneration"))
            .put("payload", JSONObject()).toString()
        }
        events.addLast(message)
      }
    }
    return true
  }

  @Synchronized fun hasMessages(): Boolean = replies.isNotEmpty() || checkout.isNotEmpty() ||
    standaloneEvents.isNotEmpty() || standaloneOutcomes.isNotEmpty() || events.isNotEmpty() || features != null || overflow != null

  @Synchronized fun poll(): String? {
    replies.entries.firstOrNull()?.let { (id, value) ->
      replies.remove(id); admittedCloud.remove(id); admittedStandalone.remove(id); return value
    }
    if (checkout.isNotEmpty()) return checkout.removeFirst()
    if (standaloneOutcomes.isNotEmpty()) return standaloneOutcomes.removeFirst()
    if (standaloneEvents.isNotEmpty()) return standaloneEvents.removeFirst().message
    overflow?.let { overflow = null; return it }
    features?.let { features = null; return it }
    return events.removeFirstOrNull()
  }
}
