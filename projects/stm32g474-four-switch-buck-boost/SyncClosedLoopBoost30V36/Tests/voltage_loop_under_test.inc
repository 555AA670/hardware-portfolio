static void ControlVoltage(void)
{
 uint32_t p=Lock();
 uint32_t active=cb_running && !cb_fault && cb_control;
 uint16_t raw=cb_raw[1];
 uint32_t duty=pattern.output_permille;
 Unlock(p);
 if(!active)return;

 BoostVoltage next=voltage;
 uint32_t mv=Millivolts(raw);
 if(!voltage_seeded)BoostVoltage_Track(&next,duty,mv);
 else duty=BoostVoltage_Update(&next,mv);

 p=Lock();
 active=cb_running && !cb_fault && cb_control;
 if(active)pattern.output_permille=duty;
 Unlock(p);
 if(active){voltage=next;voltage_seeded=1U;}
}

