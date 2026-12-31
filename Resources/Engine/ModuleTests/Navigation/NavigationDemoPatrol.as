//
// Created by Monika on 31.12.2026.
//

class NavigationDemoPatrol : ScriptBehaviour
{
    FVector3 target;
    float waitTime = 1.0f;
    bool returnByWarp = false;

    private NavAgent@ m_agent;
    private FVector3 m_start;
    private bool m_hasStart = false;
    private bool m_isReturning = false;
    private float m_waitLeft = 0.0f;

    void Awake()
    {
        gameObject.GetComponent(@m_agent);

        if (!m_hasStart) {
            m_start = gameObject.GetTransform().GetGlobalTranslation();
            m_hasStart = true;
        }
    }

    void Start()
    {
        Go();
    }

    void OnNavigationArrived()
    {
        m_waitLeft = Math::Max(waitTime, 0.01f);
    }

    void Update(float dt)
    {
        if (m_waitLeft <= 0.0f)
            return;

        m_waitLeft -= dt;
        if (m_waitLeft > 0.0f)
            return;

        if (returnByWarp) {
            if (m_agent !is null)
                m_agent.Warp(m_start);
        }
        else {
            m_isReturning = !m_isReturning;
        }

        Go();
    }

    private void Go()
    {
        if (m_agent !is null)
            m_agent.SetDestination(m_isReturning ? m_start : target);
    }
}
